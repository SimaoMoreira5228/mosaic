# Mosaic ownership spec

This is the memory half of Mosaic: places, moves, borrows, views, drop glue, linear values,
cleanup and unsafe boundaries. The language-level syntax lives in `spec/language.md`. This
file is about what the borrow/ownership checker must accept or reject, and in what order
cleanup happens at runtime.

The reference implementation splits the check in two on purpose: a fast analysis computes
facts and a small independent validator replays the MIR claims. Both must agree. The Lean
model in `proofs/mosaic-core` covers a small core of these rules as research evidence, not as
a full implementation proof. If a rule below has no lossless test on both the analysis and
validator paths, that is a hole in the suite, not permission to skip the rule.

## How the test links work

Same shorthand as `spec/language.md`:

- Positive acceptance program: `compiler/acceptance/programs/<name>.mos`; the runner executes
  it through the interpreter, generated C, and ASan/UBSan (unless it is a concurrency
  program, which uses `compiler/acceptance/concurrency/` and the concurrency test block).
- Compile-fail acceptance program: `compiler/acceptance/reject/<name>.mos`; its `.expected`
  names the required diagnostic and exit status.
- Unit tests: `compiler/own/tests/*.cpp` are ownership/validator tests using `Program` and
  `has_code(...)`; `compiler/sema/tests/*.cpp` are type/rule checks; `compiler/mir/tests/*.cpp`
  and `compiler/interp/tests/*.cpp` cover lowering and execution; `compiler/front/tests/*.cpp`
  covers parsing.
- Golden tests under `compiler/interp/tests/golden/`, `compiler/own/tests/golden/` and
  `compiler/mir/tests/golden/` run the matching interpreter/C/MIR golden targets.
- `--verify-each` CTests (`acceptance.verify_each.*`) run the MIR verifier and independent
  validator on the named acceptance files.

## 1. Value classes

### O1. Copy, affine and linear values

Every type is exactly one of:

- **Copy**: plain data that copies freely. Built-in scalars, references, raw pointers,
  shared slices, `string_view`, `byte_view`, `c_string_view`, arrays of Copy elements,
  tuples/Option/Result whose elements are Copy, distinct aliases of Copy types, and
  user structs/enums that explicitly declare `: Copy` and pass the structural field check are
  Copy. `string`, `&mut T`, `slice_mut<T>`, closures and `FnOnce` are never Copy.
- **Affine**: owned, movable but not copyable; the compiler generates drop glue. Every
  ordinary struct/enum with fields or payloads is affine unless marked `@linear`. A generic
  type parameter is affine unless it has the `Linear` bound.
- **Linear** (`@linear` on a struct/enum): owned, movable, not copyable, and **MUST** be
  consumed exactly once on every path. A linear type cannot declare `drop` and cannot be
  `Copy`. A struct, enum, array, tuple, `Option` or `Result` containing a linear field,
  payload or argument is itself linear.

A type parameter `T: Linear` accepts both affine and linear arguments, is treated as linear
inside the generic body, and can be passed only to other `T: Linear` positions (not to an
unbounded parameter). A type parameter cannot combine `Linear` and `Copy`. A generic type
with a `T: Linear` parameter is linear when instantiated with a linear type and affine when
instantiated with an affine one. `@linear` is not allowed on functions or `@repr(union)`
structs. The `Copy` check is structural: adding a non-Copy field makes the conformance fail
for every user of the type, and there is no `@derive(Copy)`.

Tests:
- Positive: `compiler/sema/tests/check_linear.cpp` (`Linear.AttributeIsAcceptedOnStructsAndEnums`,
  `Linear.AffineStructsMayDeclareDrop`, `Linear.LinearBoundAcceptsLinearArguments`,
  `Linear.LinearBoundAlsoAcceptsAffineArguments`, `Linear.GenericContainersPropagateLinearArguments`,
  `Linear.LinearParametersCanFlowIntoLinearParameters`); `compiler/sema/tests/check_items.cpp`
  (`CopyConformance.*` positive); `compiler/acceptance/programs/copy.mos`,
  `compiler/acceptance/programs/result_unwrap_on_linear.mos`.
- Compile-fail: `compiler/sema/tests/check_linear.cpp`
  (`Linear.AttributeIsRejectedOnFunctions`, `Linear.CannotBeCopy`, `Linear.CannotDeclareDrop`,
  `Linear.StructContainingALinearFieldCannotBeCopy`, `Linear.CopyBoundRejectsLinearArguments`,
  `Linear.LinearParametersCannotFlowIntoAffineParameters`,
  `Linear.ALinearParameterCannotAlsoBeCopy`); `compiler/sema/tests/check_items.cpp`
  (`CopyConformance.NonCopyFieldsAreRejected`, `EqConformance.EqIsRejectedOnUnions`,
  `Derives.DeriveAttributeIsRejected`); `compiler/acceptance/reject/file_in_vector.mos`,
  `compiler/acceptance/reject/result_unwrap_rejects_linear_error.mos`.
- Interpreter/C/sanitizer: `compiler/interp/tests/golden/glue_*.mos`,
  `linear_glue.mos`, `linear_generic.mos`; acceptance `copy.mos`,
  `result_unwrap_on_linear.mos`, `tuples.mos` (all run through interpreter, generated C and
  sanitizers).

### O2. Automatic drop glue and `drop`

An affine value's drop glue is generated per concrete type. The order for a struct is: the
user's `drop(&mut self)` method first (if declared), then fields in declaration order. For an
enum it drops the active variant's payload; for an array it drops elements in index order;
for `Option`/`Result` it drops the active payload; for `Copy` types and references there is
no glue. The supported destructor hook is a method named `drop` (`fn drop(&mut self)`); the
compiler calls it from generated glue and discards any return value, so a type whose release
can fail is `@linear` or provides a consuming `close(self) -> Result<...>` method instead.
Drop glue runs on every ordinary exit edge: fallthrough scope exit, `return`, `break`,
`continue`, and `try` error returns, in reverse declaration/scope order (LIFO relative to
registration). Moved values are skipped by their old owner; a value that is moved on some
paths only gets a drop flag. A trap aborts and runs no drop/defer code. Destroying a value by
destructuring drops only the fields that remain unbound; the scrutinee's own glue does not
run. Assigning over an owned value evaluates the RHS first, drops the old value, then stores
the new one. Unbound temporaries drop at the end of the statement; a borrowed temporary bound
in a `let` lives to the end of the enclosing scope and is dead before the temporary drops.

Tests:
- Positive: `compiler/mir/tests/lower_cleanup.cpp` (`DropTypesGetDropIfAvailableAtScopeExit`,
  `DropRunsOnEarlyReturns`, `ParametersWithDropAreDroppedAtExit`,
  `AggregatesHoldingDropTypesAreDropped`, `CopyAggregatesAreNotDropped`,
  `UnboundTemporariesAreDroppedAtTheEndOfTheStatement`, `AssignmentDropsTheOldValueFirst`,
  `DestructuringForgetsTheConsumedValue`); `compiler/interp/tests/cleanup.cpp`
  (`DropRunsInReverseDeclarationOrder`, `MovedValuesAreNotDroppedByTheirOldOwner`,
  `NestedScopesDropBeforeOuterOnes`, `DefersAndDropsInterleaveByRegistration`);
  `compiler/interp/tests/golden/drop_order.mos`, `glue_control.mos`, `glue_nested.mos`,
  `glue_assign.mos`, `glue_temporaries.mos`, `glue_option.mos`, `glue_generic.mos`,
  `glue_closure.mos`; `compiler/acceptance/programs/tuples.mos`,
  `compiler/acceptance/programs/destructure_drop.mos`,
  `compiler/acceptance/programs/temporary_borrows.mos`.
- Compile-fail: `compiler/sema/tests/check_linear.cpp` (`Linear.CannotDeclareDrop`,
  `Linear.CannotBeCopy`); `compiler/acceptance/reject/copy_return_inside_defer.mos`,
  `copy_try_inside_defer.mos`, `copy_moved_while_defer_pending.mos`,
  `copy_consumed_after_errdefer.mos`, `destructure` partial-move cases in
  `compiler/own/tests/analysis.cpp` (`Ownership.PartialMoveOutOfWholeCleanupValueIsRejected`,
  `Ownership.PartialMoveOutOfDropGlueIsRejectedAtTheMove`).
- Interpreter/C/sanitizer: the `glue_*` golden cases and acceptance `tuples.mos`,
  `destructure_drop.mos`, `drop_arena.mos`; MIR/runtime behavior is checked in both
  interpreter and generated C.

### O3. Places, moves, copies and partial moves

A place is a variable, a field projection, an index projection, a dereference, or an
aggregate subobject. Using a non-Copy place as a value (passing it, assigning it, returning
it, or writing `move(place)`) moves it. `move(x)` is accepted as an explicit marker and
behaves the same as a by-value use of `x`; Copy places copy. A moved-from place cannot be
read, borrowed, moved again, or released until it is assigned again; reassigning restores it.
`&mut`/reference reborrows are handled by the borrow rules below. Partial moves are
field-sensitive for ordinary structs and tuples, but moving a field out of a value that has
drop glue (affine) or is linear is rejected with `E-MOVE-PARTIAL-DROP`, because the whole
value's glue or consumption needs every field. Destructuring in `let`, `match`, `if let`,
`while let` or `try` is allowed: bound fields move, unbound fields are dropped immediately.
A linear value may only be used once on a path; passing a moved value is `E-MOVE-USE`, and a
branch/loop join where one path moved and the other did not is `E-MOVE-USE` or `E-OWN-JOIN`.

Tests:
- Positive: `compiler/own/tests/analysis.cpp` (`Ownership.ReinitializationRestoresUse`,
  `Ownership.PartialMovesAreFieldSensitive`, `Ownership.DisjointFieldBorrowsAreAccepted`);
  `compiler/acceptance/programs/field_read_then_conditional_move.mos`;
  `compiler/acceptance/programs/tuples.mos`
  (moves non-Copy `Noisy` values and `Database`), `compiler/acceptance/programs/copy.mos`
  (Copy data), `compiler/acceptance/reject/argument_move_while_borrowed.mos` is a
  compile-fail check; positive side is `compiler/interp/tests/golden/glue_branches.mos`.
- Compile-fail: `compiler/own/tests/analysis.cpp`
  (`Ownership.UseAfterMoveIsRejected`, `Ownership.MaybeMovedAfterJoinIsRejected`,
  `Ownership.MoveInsideLoopReachesTheNextIteration`,
  `Ownership.PartialMoveOutOfWholeCleanupValueIsRejected`,
  `Ownership.PartialMoveOutOfDropGlueIsRejectedAtTheMove`,
  `Ownership.MovingOrAssigningABorrowedPlaceConflicts`); acceptance rejects
  `tuple_use_after_move.mos`, `collections_use_after_move.mos`,
  `argument_move_while_borrowed.mos`, `copy_moved_while_defer_pending.mos`,
  `while_let_linear_place.mos`.
- Interpreter/C/sanitizer: `compiler/acceptance/programs/tuples.mos`,
  `compiler/interp/tests/golden/glue_assign.mos`, `glue_branches.mos`.

## 2. Borrows and views

### O4. Shared and exclusive borrows

`&T` is a non-null shared borrow; `&mut T` is a non-null exclusive borrow. At any program
point a place is either free, shared-borrowed any number of times, or mutably/exclusively
borrowed once. Taking an exclusive borrow while any shared/exclusive borrow is live, taking a
shared borrow while an exclusive borrow is live, mutating/moving/dropping a borrowed place,
or returning a borrow of a local is an error (`E-BORROW-CONFLICT` or `E-BORROW-ESCAPE`).
Borrows are non-lexical: a borrow ends after its last use, but a view that carries the loan
counts as a use until the view itself is dead. Operands evaluate left to right, and a borrow
used by a later operand or the assignment target is still live while earlier operands run:
moving a value while another argument borrows it, assigning to a place while its borrow is
still used, or mutating a place through a borrow while a shared view is live is rejected.
`&mut` places are reborrowed at call arguments and when passing through `&mut` parameters;
arrays and `&mut` slices coerce to shared slices, and arrays coerce to `mut` slices when the
place allows it. Safe references cannot be null, dangling, out-of-bounds or conflicting; a
reference to a block-local cannot outlive that block, and a reference stored through a
`&mut` parameter cannot point at a local of the callee.

Tests:
- Positive: `compiler/acceptance/programs/reborrow_mut_reference.mos`,
  `reborrow_slice_mut.mos`, `temporary_borrows.mos`,
  `copy_of_view_struct_through_slice_get.mos`,
  `compiler/own/tests/analysis.cpp` (`Ownership.BorrowedTemporaryLivesUntilItsScopeEnds`,
  `Ownership.DisjointFieldBorrowsAreAccepted`,
  `Ownership.ReferenceToBlockLocalMayDieWithItsBlock`,
  `Ownership.ReceiverBorrowIsReservedUntilTheCall`).
- Compile-fail: `compiler/acceptance/reject/temporary_borrow_conflict.mos`,
  `temporary_borrow_escapes.mos`, `view_outlives_block_scope.mos`,
  `argument_move_while_borrowed.mos`,
  `view_stored_through_mut_parameter_block.mos`,
  `view_stored_through_mut_parameter_assign.mos`,
  `view_stored_through_mut_parameter_call.mos`,
  `reborrow_view_then_reuse.mos`, `structures_chain_view_escapes.mos`,
  `structures_node_view_escapes.mos`, `json_child_view_across_move.mos`,
  `json_view_of_local_string.mos`, `http_request_outlives_cleared_input.mos`,
  `compiler/own/tests/analysis.cpp` (`Ownership.SharedAndExclusiveBorrowsConflict`,
  `Ownership.BorrowedTemporaryConflictsWithMutation`,
  `Ownership.ReturningALocalBorrowEscapes`,
  `Ownership.ReferenceToBlockLocalMayNotOutliveItsBlock`).
- Interpreter/C/sanitizer: `compiler/acceptance/programs/temporary_borrows.mos`,
  `reborrow_mut_reference.mos`, `reborrow_slice_mut.mos`,
  `compiler/interp/tests/golden/ref_patterns.mos`.

### O5. Views and view origins

A **view** is a type that contains a borrow, slice/view (`string_view`, `byte_view`,
`c_string_view`), a closure that captures by borrow, or another view in any field, variant
payload or generic argument. A view carries the loans of the values it was built from. The
rules:

1. A function returning a view directly (or through a structural wrapper such as
   `Option`/`Result`/tuple/array) with no `self` may take loans from exactly one borrowed
   parameter. If it has several borrowed parameters and the return type is a view, the
   declaration is rejected with `E-TYPE-AMBIGUOUS-BORROW` (naming the candidates). Methods
   use `self` as the designated origin. An aggregate struct/enum that holds several views
   from several arguments is allowed, carries all those loans, and remains sound at the cost
   of sometimes being more restrictive than a single-origin view.
2. A view cannot be returned or stored past the life of its origin. Returning a view of a
   callee local, storing a callee-local view into a `&mut` parameter, pushing a view into a
   container that outlives its origin, or keeping a view in a struct/enum/Option that escapes
   is `E-BORROW-ESCAPE` or `E-BORROW-CONFLICT`. A container of views is itself a view.
3. While a view is live, its origin cannot be mutated, moved or released; operations that
   invalidate a view (pushing/reallocating a `Vec`/`Map`, moving the owning `String`, leaving
   the origin's block, clearing the origin input) are `E-BORROW-CONFLICT` when the view is
   used afterwards. A view of an `&mut self` method only borrows the returned view's origin
   under the method's signature rule; a method returning a view from an extra borrowed
   parameter is not allowed to make that extra parameter the return origin.
4. A view stored in a generic field, wrapper, enum payload or `Option` still tracks the
   origin (this is why phantom-like wrappers cannot hide a borrow).
5. `&self` gives a shared binding; `&mut self` can give a mutable binding in patterns where
   the pattern explicitly asks for it; matching through references defaults to the reference
   mode and shared dominates nested mutable borrows (see `spec/language.md` C3).

Tests:
- Positive: `compiler/sema/tests/check_borrow_signature.cpp`
  (`BorrowSignature.SingleBorrowedParameterIsTheOrigin`,
  `BorrowSignature.SelfIsTheDesignatedOrigin`,
  `BorrowSignature.AggregatesMayHoldSeveralViews`);
  `compiler/acceptance/programs/view_ast_from_mut_self_parser.mos`,
  `view_through_local_wrapper.mos`, `view_from_method_with_extra_borrow.mos`,
  `cursor_view_from_mutable_receiver.mos`,
  `copy_of_view_struct_through_slice_get.mos`,
  `structures_handles.mos`, `json.mos`, `http_parser.mos`,
  `compiler/own/tests/analysis.cpp` (`Ownership.MethodViewDoesNotCarryExtraBorrowedArgument`,
  `Ownership.FreeFunctionSingleViewCarriesTheParameterLoan`,
  `Ownership.AggregateViewCarriesEveryBorrowedArgument`,
  `Ownership.LocalWrapperWithGenericFieldKeepsViewLoans`,
  `Ownership.CopyViewStructSurvivesSliceGetThroughReference`).
- Compile-fail: `compiler/sema/tests/check_borrow_signature.cpp`
  (`BorrowSignature.ViewFromTwoBorrowedParametersIsAmbiguous`);
  `compiler/acceptance/reject/view_from_single_borrowed_parameter.mos` (escape),
  `view_from_local_owner_wrapper.mos`, `view_container_escape.mos`,
  `view_pushed_into_vec_parameter.mos`, `view_outlives_block_scope.mos`,
  `view_stored_through_mut_parameter_call.mos`,
  `view_stored_through_mut_parameter_block.mos`,
  `view_stored_through_mut_parameter_assign.mos`,
  `method_view_from_extra_parameter.mos`, `phantom_handle_of_view_payload.mos`,
  `for_item_outlives_vec_mutation.mos`, `for_item_outlives_iterator.mos`,
  `collections_view_across_insert.mos`, `collections_view_outlives_map.mos`,
  `collections_remove_while_viewed.mos`, `ini_text_view_across_open_section.mos`,
  `line_reader_view_across_next_line.mos`, `lru_view_across_put.mos`,
  `structures_view_across_push.mos`, `structures_view_across_remove.mos`,
  `view_through_local_wrapper` positive is paired with these rejections;
  `compiler/own/tests/validator.cpp` (`Validator.RejectsAReturnedViewFromANonDesignatedParameter`,
  `Validator.RejectsFactsThatDropAParameterOrigin`).
- Interpreter/C/sanitizer: `compiler/acceptance/programs/view_ast_from_mut_self_parser.mos`,
  `view_through_local_wrapper.mos`, `view_from_method_with_extra_borrow.mos`,
  `structures_handles.mos`, `json.mos`, `view_*` acceptance programs all run through C and
  sanitizers; `compiler/own/tests/golden/*.own` has ownership diagnostic goldens.

## 3. Linear values and cleanup

### O6. Every linear value is consumed exactly once

A `@linear` value **MUST** be consumed on every path: passed by value to a function, returned,
or destructured completely (a pattern binding every linear field counts as consuming it).
Reaching the end of a scope/function with a live linear value, returning without it, leaving
it in an unbound temporary, overwriting it, or losing it on a `break`/`continue`/`try` error
edge is `E-OWN-UNCONSUMED`. Consuming it on one branch and leaving it available on another is
`E-OWN-JOIN`. A linear value cannot be overwritten through `&mut`; use `std.core.mem.replace`
or `swap` (which require `T: Linear`). A container/Option/Result holding linear values is
linear and must be consumed as a whole or destructured completely. `if let` / `while let` on
a linear scrutinee are allowed for a top-level variant pattern with irrefutable subpatterns
when no remaining variant has a linear payload; nested refutable patterns are rejected
(`E-OWN-JOIN`), and reusing a linear place in `while let` is `E-MOVE-USE`. A linear value in
a `Option`/`Result` cannot be dropped by an affine-only method; `std/core/option.mos` and
`std/core/result.mos` provide linear-bounded methods for the legal cases.

Tests:
- Positive: `compiler/own/tests/linear.cpp` (`Linear.ConsumedValuesAreAccepted`,
  `Linear.EveryAcceptedBodyIsValidated`, `Linear.ResultUnwrapConsumesLinearPayload`);
  `compiler/own/tests/linear_generic.cpp` (`GenericLinear.ConsumedParametersAreAccepted`,
  `GenericLinear.EveryAcceptedBodyIsValidated`); `compiler/interp/tests/golden/linear_glue.mos`,
  `linear_generic.mos`, `linear_wrapper.mos`, `linear_errdefer.mos`,
  `compiler/acceptance/programs/linear_if_let.mos`,
  `compiler/acceptance/programs/result_unwrap_on_linear.mos`,
  `compiler/acceptance/programs/closure_consumes_linear.mos`,
  `compiler/stdlib/tests/selftest/option_result.mos`.
- Compile-fail: `compiler/own/tests/linear.cpp`
  (`Linear.ForgottenValueIsUnconsumed`, `Linear.ConsumingOnOneBranchIsAJoinError`,
  `Linear.EveryEarlyExitMustConsume`, `Linear.LoopsCannotConsumeAnOuterValueTwice`,
  `Linear.OverwritingAnAvailableValueIsRejected`, `Linear.UnboundResultsAreRejected`,
  `LinearValidator.RejectsAClaimThatForgetsTheMove`,
  `LinearValidator.RejectsAClaimThatForgetsTheBranchJoin`);
  `compiler/acceptance/reject/file_forgotten.mos`, `file_closed_on_one_branch.mos`,
  `file_closed_twice.mos`, `file_failure_dropped.mos`, `file_leaked_by_early_return.mos`,
  `file_leaked_by_try.mos`, `file_overwritten.mos`, `file_used_after_close.mos`,
  `result_unwrap_double_consumes.mos`, `result_unwrap_leaks_linear.mos`,
  `if_let_linear_payload.mos`, `if_let_nested_refutable.mos`, `while_let_linear_place.mos`,
  `tuple_linear_leak.mos`, `linear_move_capture.mos`,
  `closure_once_forgets_linear_capture.mos`, `closure_once_forgets_linear_parameter.mos`.
- Interpreter/C/sanitizer: `compiler/acceptance/programs/linear_if_let.mos`,
  `result_unwrap_on_linear.mos`, `closure_consumes_linear.mos`, `drop_arena.mos`;
  `--verify-each` acceptance tests run the independent validator on
  `compiler/acceptance/programs/linear_if_let.mos` and `detached_values.mos`.

### O7. `defer` and `errdefer`

`defer expr;` (call form) evaluates/captures its arguments at registration and runs the
call when the enclosing scope exits; `defer { ... }` (block form) evaluates the block at
exit. `errdefer` behaves the same but runs only on error edges (`return Err(...)`, `try`
error propagation, or a return value whose error variant is chosen at runtime). Deferred
actions run LIFO on every ordinary exit edge, interleaved with drop glue by registration
order. `defer` is for side effects (unlock, restore flag, remove temp file), not for
releasing owned values; never manually release a value whose drop glue owns it. A deferred
block cannot contain `return`, `break`, `continue` or `try` that leaves the defer (loops
inside a defer may use `break`/`continue` within that loop). A pending plain `defer` pins the
places it reads: moving the value before the defer runs is `E-CLEANUP-PENDING-MOVE`, and a
value consumed directly plus in a pending defer is a double use (`E-MOVE-USE`). A linear
value can be consumed inside a block `errdefer`; the success path must still consume it or
discharge the errdefer by moving/returning it. `errdefer` call form captures operands at
registration, so `errdefer close(db)` consumes `db` immediately and is rejected where a
block is needed. Traps do not run defer/errdefer.

Tests:
- Positive: `compiler/mir/tests/lower_cleanup.cpp` (`DeferRunsOnFallthrough`,
  `DeferRunsOnEveryReturnPath`, `DeferIsLifo`,
  `DeferredCallOperandsAreCapturedAtRegistration`, `DeferBlocksRunWhenLeavingTheScope`,
  `BreakAndContinueRunLoopScopedDefers`, `OuterDefersSurviveBreak`,
  `ErrdeferOnlyRunsOnErrorEdges`, `ReturningErrRunsErrdefer`, `ReturningOkSkipsErrdefer`,
  `ReturningUnknownResultsDecidesAtRuntime`, `TryErrorEdgeRunsEveryPendingCleanup`,
  `TrapsDoNotRunDefers`, `LoopsInsideDeferBlocksMayBreak`);
  `compiler/interp/tests/cleanup.cpp` (`DefersRunInReverseOrderOnNormalExit`,
  `ErrdeferSkippedOnSuccessAndRunOnFailure`,
  `ErrdeferOnlyCoversWhatWasRegisteredBeforeTheFailure`,
  `DefersRunOnEveryLoopExit`, `ArgumentsAreCapturedAtRegistrationTime`,
  `DefersAndDropsInterleaveByRegistration`); `compiler/interp/tests/golden/cleanup.mos`,
  `linear_errdefer.mos`, `drop_order.mos`; `compiler/own/tests/late_defer.cpp`
  (`LateDefer.DeferredBlocksMayConsumeLinearPlaces`,
  `LateDefer.TheCallFormStillEvaluatesAtRegistration`).
- Compile-fail: `compiler/mir/tests/lower_cleanup.cpp`
  (`ControlFlowInsideDeferIsRejected`); `compiler/acceptance/reject/copy_return_inside_defer.mos`,
  `copy_try_inside_defer.mos`, `copy_moved_while_defer_pending.mos`,
  `copy_consumed_after_errdefer.mos`, `file_leaked_by_try.mos`,
  `file_leaked_by_early_return.mos`; `compiler/own/tests/late_defer.cpp`
  (`LateDefer.AnErrdeferThatNothingDischargesLeaksOnSuccess`,
  `LateDefer.ConsumingDirectlyAndInAPlainDeferIsRejected`,
  `LateDefer.MovingTheValueBeforeALaterFailureIsRejected`,
  `LateDefer.ADeferInsideABranchDoesNotCoverTheOuterValue`);
- Interpreter/C/sanitizer: `compiler/acceptance/programs/tuples.mos`,
  `compiler/acceptance/programs/destructure_drop.mos`,
  `compiler/acceptance/programs/linear_if_let.mos`, `compiler/interp/tests/golden/cleanup.mos`
  and `linear_errdefer.mos`.

### O8. Unsafe boundaries and deliberate abandonment

Safe code cannot dereference `raw<T>`, perform raw pointer reads/writes/copies/drops, cast an
integer to a pointer, access a mutable static, read a union field, call a raw C function or
`c_variadic` function, call an `unsafe fn`, or use `unsafe` constructors such as
`c_string_view.from_raw`/`string_view.from_parts`/`ptr_*`/`mem.abandon`. Those operations
**MUST** be inside `unsafe { ... }` or an `unsafe fn`; an `@permissive;` module relaxes only
the raw-operation check for code lexically in that module, never type/ownership/borrow
checking. Inside `unsafe`, type checking, move tracking and borrow checking of safe values
continue. `unsafe` is scoped: leaving the block returns to strict checking. `unsafe fn` must
be called from an unsafe context, and a callback or function pointer passed to C must be a
compatible `fn(...)` pointer value. `unsafe { mem.abandon(value) }` consumes an affine or
linear value without running release; it is listed in `--trust-report` and is outside the
no-forget promise. `--trust-report` lists every unsafe block and the raw operations/contract
uses by module; strict modules do not get to hide unsafe behavior in a permissive import.

Tests:
- Positive: `compiler/sema/tests/check_ops.cpp`
  (`Unsafe.UnsafeBlockAllowsRawDereference`,
  `Unsafe.UnsafeFunctionAllowsRawDereference`, `Unsafe.UnsafeDoesNotLeakOutOfTheBlock`),
  `compiler/driver/tests/permissive.cmake` (`driver.permissive` checks
  `Unsafe.PermissiveModuleAllowsRawOperations` and strict-module behavior),
  `compiler/acceptance/programs/structures_intrusive.mos`,
  `compiler/acceptance/programs/mem_abandon.mos`,
  `compiler/driver/tests/trust_report.cmake` (`driver.trust_report` checks counts and sorting),
  `compiler/driver/tests/permissive.cmake` (`driver.permissive` checks permissive versus
  strict behavior).
- Compile-fail: `compiler/acceptance/reject/c_free_without_unsafe.mos`,
  `c_callback_store_without_unsafe.mos`, `mem_abandon_requires_unsafe.mos`,
  `structures_deref_without_unsafe.mos`, `structures_unlink_without_unsafe.mos`;
  `compiler/sema/tests/check_ops.cpp` (`Unsafe.RawDereferenceNeedsUnsafe`,
  `Unsafe.StrictModuleStillNeedsUnsafe`, `Unsafe.CallingUnsafeFunction`,
  `Unsafe.UnsafeDoesNotLeakOutOfTheBlock`, `Unsafe.IntegerToPointerCastNeedsUnsafe`);
  `compiler/driver/tests/permissive.cmake` owned-value section expects `E-MOVE-USE` in a
  permissive module.
- Interpreter/C/sanitizer: `compiler/acceptance/programs/structures_intrusive.mos` includes
  unsafe list operations and runs through interpreter, C and ASan/UBSan; same for
  `compiler/acceptance/programs/structures_handles.mos` and `c_programs/file_wrapper.mos`
  (interpreter/C and sanitizers via acceptance C program rules).

### O9. Concurrency ownership: `Detached`, threads and channels

Thread-safe ownership uses one marker: a type is **Detached** if it contains no borrow,
view, raw pointer, closure capturing a borrow, or `@confined` thread-affine handle at any
depth. Owned heap values (`Unique`, `Vec`, `String`, `Map`, `SlotPool` containers) are
Detached when their elements/allocators are. A type parameter is Detached only when bounded
by `Detached`; generic wrappers propagate the bound. `thread.spawn` accepts a closure whose
captures and result are Detached and produces a linear/joinable handle; `JoinHandle<T>` must
be joined or detached exactly once (linear), a `void` join handle may be detached, and a trap
in a worker aborts the process without unwinding. `std.sync.channel.Channel.new_in` creates a
bounded channel; `Sender<T: Detached>` and `Receiver<T: Detached>` move ownership of sent
values. Sending moves the value out of the sender (use after send is `E-MOVE-USE`), a closed
sender returns the value, cloning a sender is allowed, and dropping endpoints runs drop glue
for queued values. `@confined` handles (for example `SlotPool`'s `Handle<T>`) cannot cross
threads; shared borrows/views/raw pointers cannot be sent or captured. `std.thread` and
`std.sync.channel` exist only in hosted profiles.

Tests:
- Positive: `compiler/acceptance/concurrency/thread_capture_owned.mos`,
  `thread_join.mos`, `thread_detach.mos`, `thread_trap_handler.mos`,
  `channel_roundtrip.mos`, `channel_backpressure.mos`, `channel_drop.mos`,
  `channel_linear.mos`, `channel_multiple_senders.mos`, `channel_allocator.mos`;
  `compiler/acceptance/programs/detached_values.mos`;
  `compiler/sema/tests/check_detached.cpp` (`Detached.OwnedValuesAreAccepted`,
  `Detached.LinearContentsAreDetachedButNeedTheLinearBound`,
  `Detached.GenericWrappersPassThroughDetachedBounds`,
  `Detached.OwnedContainersFollowTheirElements`,
  `Detached.StructLiteralsCheckGenericBounds`, `Detached.ClosuresFollowTheirCaptures`);
- Compile-fail: `compiler/sema/tests/check_detached.cpp`
  (`Detached.BorrowsAreRejectedWithTheirFieldPath`,
  `Detached.ViewsRawPointersAndConfinedTypesAreRejected`,
  `Detached.UnboundedParametersAreNotDetached`,
  `Detached.RawHoldingContainersAreNotDetached`,
  `Detached.ConfinedAttributeSyntaxAndConformance`); acceptance rejects
  `detached_borrow.mos`, `detached_closure.mos`, `detached_handle.mos`,
  `detached_nested.mos`, `detached_raw.mos`, `detached_unbounded.mos`,
  `detached_vec.mos`, `detached_view.mos`, `concurrency_forget_handle.mos`,
  `concurrency_join_twice.mos`, `concurrency_lose_linear_message.mos`,
  `concurrency_receiver_after_move.mos`, `concurrency_receiver_two_threads.mos`,
  `concurrency_sender_after_move.mos`, `concurrency_send_borrow.mos`,
  `concurrency_send_confined.mos`, `concurrency_send_raw.mos`,
  `concurrency_send_view.mos`, `concurrency_spawn_capture_borrow.mos`,
  `concurrency_spawn_return_borrow.mos`, `concurrency_generic_spawn.mos`.
- Interpreter/C/sanitizer/TSan: the concurrency acceptance directory gets
  `acceptance.concurrency.interp.*`, `acceptance.concurrency.cgen.*`,
  `acceptance.concurrency.sanitized.*` and `acceptance.concurrency.tsan.*` tests when the
  compilers/toolchains are available; `compiler/acceptance/CMakeLists.txt` lists the exact
  matrix and `acceptance.verify_each.concurrency_thread_join` / `channel_roundtrip` run the
  independent verifier.

### O10. Allocators, arenas and leak accountability

Allocation is explicit through `Allocator` implementations. Every allocating operation has a
fallible primary form (`try_push`, `try_reserve`, `alloc`) returning `Result`; hosted
convenience forms may call the OOM handler (default abort), while the freestanding profile is
fallible-only. A value allocated with allocator `A` must be freed through `A`; collections
carry their allocator in their type. `Bump` is `@arena`: a generic list/type whose allocator
argument is an `@arena` type can only store `Copy` values (`E-TYPE-ARENA`); `DropArena<T>`
in `std.alloc.drop_arena` is the owned-value arena and runs registered drop glue in reverse
allocation order on `reset`, consuming `&mut self` so no view into the arena can be live at
reset. A `Tracking` allocator reports live blocks and allocations in development builds; it
is the runtime companion to static leak checking. Plain `Bump` reset does no cleanup, so
non-Copy values there are rejected even if the container itself would drop its elements.
There is no hidden allocation in language constructs; constructors are named static
factories (`Vec.new_in(alloc)`, `String.new_in(alloc)`, `Bump.from_words(...)`).

Tests:
- Positive: `compiler/sema/tests/check_arena.cpp`
  (`Arena.CopyValuesMayLiveInAnArena`, `Arena.StructLiteralsAcceptCopyValuesAndOrdinaryAllocators`,
  `Arena.OrdinaryAllocatorsAcceptAnyValue`); `compiler/acceptance/programs/drop_arena.mos`
  (DropArena drop order and reset invalidation); `compiler/stdlib/tests/selftest/alloc.mos`,
  `unique.mos`, `pool.mos`, `vec.mos`, `map.mos`, `string.mos`);
  `compiler/acceptance/programs/collections.mos` (fallible `try_push`/`try_insert` paths and
  tracking leak count); `compiler/driver/tests/trust_report.cmake` checks the raw memory
  primitives and allocator unsafe sites in `--trust-report`.
- Compile-fail: `compiler/sema/tests/check_arena.cpp`
  (`Arena.AttributeIsRejectedOnFunctions`, `Arena.DropTypesAreRejected`,
  `Arena.StructLiteralsRejectDropTypes`, `Arena.GenericArgumentsAreChecked`,
  `Arena.UnboundedTypeParametersAreRejected`); `compiler/driver/tests/arena_reject.mos`
  (`arena.reject` in CTest) for `E-TYPE-ARENA`; acceptance reject
  `drop_arena_reset_borrow.mos`; `compiler/acceptance/reject/file_in_vector.mos`.
- Interpreter/C/sanitizer: `compiler/acceptance/programs/drop_arena.mos`,
  `compiler/acceptance/programs/collections.mos`, and
  `compiler/stdlib/tests/selftest/*.mos` run through interpreter, generated C and ASan/UBSan;
  `compiler/driver/tests/trust_report.cmake` checks `ptr_*` and allocator cleanup primitives.

## 4. Early returns from block arguments

### O11. The block early-return protocol

A `return value` inside a trailing block argument returns from the lexically enclosing
function, not from the block itself. Because blocks are monomorphized generic callees, this
is **not** C unwinding and **not** a trap. The compiler passes a hidden early-return flag and
result slot through active monomorphized frames. When a block returns early it writes the
value into the slot and sets the flag; every active callee that observes the flag stops,
runs its normal cleanup edges (`defer`, `errdefer`, drop glue) for its own live places, and
returns a marker. The lexically enclosing function receives the slot value and continues
from the call site. A `try` inside a block uses the same early-return mechanism for its
error value. Escaping closures, dynamic dispatch and C callbacks are excluded from this
protocol. The caller/callee must not treat the interrupted call's result as a live value:
the result is discarded on the early path, while normal paths still consume/drop results
according to ownership rules. Borrowed and linear captures follow the closure capture rules
(`Fn` vs `FnOnce`/`Linear`), and every early-return path must leave no unconsumed linear
value and no dangling borrow. The protocol is provisional until nested-frame cleanup,
borrows and linear captures are exercised together by the interpreter, generated C,
sanitizers and the validator. The current implementation and tests are the baseline.

Tests:
- Positive: `compiler/interp/tests/golden/block_nested.mos`,
  `block_try.mos`, `block_return.mos`, `block_cleanup.mos`, `block_scopes.mos`;
  `compiler/mir/tests/lower_closures.cpp` (`EveryBlockBecomesItsOwnBody`,
  `ReturnInsideABlockLowersToAnEarlyReturn`,
  `TryInsideABlockLowersToAnEarlyReturn`, `FnOnceMoveBlocksConsumeTheirEnvironment`);
  `compiler/sema/tests/check_closures.cpp`
  (`Closures.ReturnInsideBlockTargetsTheEnclosingFunction`,
  `Closures.LoopsInsideBlocksStillWork`);
  `compiler/own/tests/closures.cpp`
  (`OwnershipClosures.FnOnceEarlyReturnStillChecksLinearCapture`,
  `OwnershipClosures.FnOnceEarlyReturnCleanupIsValidated`,
  `OwnershipClosures.ValidatorAgreesWithFnOnceClosureConsumption`);
  `compiler/acceptance/programs/closures.mos`,
  `compiler/acceptance/programs/iteration.mos`;
  `compiler/sema/tests/check_closures.cpp`
  (`Closures.FnOnceBoundAcceptsAMoveBlockWithALinearCapture`).
- Compile-fail: `compiler/sema/tests/check_closures.cpp`
  (`Closures.JumpsCannotLeaveABlock`,
  `Closures.FnOnceWithALinearCaptureNeedsTheLinearBound`),
  `compiler/own/tests/closures.cpp`
  (`OwnershipClosures.FnOnceLeavesAnUnconsumedLinearCaptureRejected`,
  `OwnershipClosures.FnOnceCaptureCannotBeUsedTwice`,
  `OwnershipClosures.FnBoundStillRejectsLinearMoveCaptures`,
  `OwnershipClosures.BlocksCannotMoveOutOfBorrowedCaptures`),
  `compiler/acceptance/reject/closure_once_forgets_linear_capture.mos`,
  `closure_once_forgets_linear_parameter.mos`, `closure_once_called_twice.mos`,
  `closure_once_needs_linear.mos`, `closure_move_capture_then_use.mos`.
- Interpreter/C/sanitizer: all `block_*` golden programs are run by the interpreter and C
  golden matrix; the acceptance programs `compiler/acceptance/programs/closures.mos`
  and `compiler/acceptance/programs/iteration.mos` get interpreter, C and ASan/UBSan
  coverage. `compiler/interp/tests/traps.cpp`
  (`Traps.EarlyReturnFromABlockPropagatesThroughTheCallee`) and
  `compiler/own/tests/closures.cpp`
  (`OwnershipClosures.ValidatorAgreesWithFnOnceClosureConsumption`) cover the reference and
  validation paths.

## 5. Checker/validator obligations

### O12. The validator must reject inconsistent facts

The fast ownership analysis produces per-block claims; the independent validator replays
layout, places, moves, loans, drop decisions and obligation states. It **MUST** accept every
body the analyzer accepts and reject any forged claim that drops a moved state, loses a loan,
changes a drop decision, keeps a forgotten obligation, invents an edge to an unreachable
block, or invents/moves a parameter origin. `mosaic check --verify-each` runs the validator
after every MIR pass; the golden/acceptance suite includes normal checks and explicit
`verify_each` tests.

Tests:
- Positive: `compiler/own/tests/validator.cpp`
  (`Validator.AcceptsEveryAnalysisTheCheckerAccepts`,
  `Validator.AcceptsDesignatedOriginAndAggregateViews`,
  `Validator.ChecksEveryBodyOfAPackageWhenAsked`);
  `compiler/mir/tests/verify.cpp` (`Verify.AcceptsMinimalBody`,
  `Verify.AcceptsRegisteredThenRunObligation`,
  `Verify.AcceptsArrayRepeatWithMatchingShape`,
  `Verify.LoweredProgramsAlwaysVerify`).
- Compile-fail: `compiler/own/tests/validator.cpp`
  (`Validator.RejectsAClaimThatForgetsAMovedState`,
  `Validator.RejectsAClaimThatForgetsALoan`,
  `Validator.RejectsAWrongDropResolution`,
  `Validator.RejectsAnObligationClaimThatForgetsPending`,
  `Validator.RejectsAnUnreachableSuccessor`,
  `Validator.RejectsAMissingHolder`,
  `Validator.RejectsAReturnedViewFromANonDesignatedParameter`,
  `Validator.RejectsFactsThatDropAParameterOrigin`,
  `Validator.RejectsFactsThatForgeAParameterOrigin`,
  `Validator.RejectsFactsThatMoveAParameterOriginToAnotherParameter`,
  `Validator.ReplayFindsAReferenceThatOutlivesItsBlock`);
  `compiler/mir/tests/verify.cpp` (`Verify.RejectsUnterminatedBlock`,
  `Verify.RejectsEdgeToMissingBlock`, `Verify.RejectsNonBoolBranch`,
  `Verify.RejectsAssignmentTypeMismatch`, `Verify.RejectsMissingLocal`,
  `Verify.RejectsCheckedOperationOnBool`, `Verify.RejectsIndexWithoutUsizeLocal`,
  `Verify.RejectsUnreachableBlock`, `Verify.RejectsReturnWithPendingObligation`,
  `Verify.RejectsOutOfOrderDischarge`, `Verify.RejectsDischargeOfPlainDefer`,
  `Verify.RejectsJoinWithDifferentObligations`).
- Interpreter/C/sanitizer: `acceptance.verify_each.linear_if_let`,
  `acceptance.verify_each.detached_values`,
  `acceptance.verify_each.concurrency_thread_join`,
  `acceptance.verify_each.concurrency_channel_roundtrip`,
  `compiler/driver/tests/` `--verify-each` cases, and `compiler/own/tests/golden/*.own`.

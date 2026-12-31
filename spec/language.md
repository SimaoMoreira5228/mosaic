# Mosaic language spec

This is the rulebook for Mosaic source as the current compiler accepts it (v0.1.19). It says
what an implementation has to do. If the compiler and this file disagree, that is a bug:
write a test, fix one of them, and mention which.

I'm writing this in plain English first and putting the sharp edges next to the tests that
pin them down. A definition is just a definition. When a sentence says **MUST**,
**MUST NOT**, **SHOULD** or **MAY**, that is normative and has a test link underneath.
"Tests" is part of the rule, not decoration.

## How the test links work

There are a few test styles in this repo, so here is the shorthand:

- **Acceptance program**: `compiler/acceptance/programs/<name>.mos`. It runs through the
  interpreter (`acceptance.interp.<name>`), generated C with whichever of
  `clang`/`gcc`/`tcc` are installed (`acceptance.cgen.<cc>.O2.<name>`), and `gcc` with
  ASan/UBSan (`acceptance.sanitized.<name>`). Concurrency programs live in
  `compiler/acceptance/concurrency/` and get `acceptance.concurrency.*` tests instead.
- **Compile-fail program**: `compiler/acceptance/reject/<name>.mos` and its `.expected`.
  `acceptance.reject.<name>` runs `mosaic check` and requires the listed error code and
  exit status.
- **Unit test**: a GTest file like `compiler/sema/tests/check_generics.cpp`. Tests named
  `expect_errors(...)` are the compile-fail side; `expect_ok(...)`/`Checked` are the
  positive side. The suite and case names are in the source file.
- **Golden test**: `.mos` plus `.expected`/`.mir`/`.dump` under
  `compiler/*/tests/golden/`, driven by the matching golden runner.
- **Driver test**: a CMake script under `compiler/driver/tests/` exercising the CLI,
  contracts, packaging, analyzer or cross-target support.

A rule may point to one acceptance program and call that the end-to-end coverage; that
program already includes interpreter, generated C and sanitizer runs. For compile-fail
rules where only a semantic unit test exists, the unit test is the compile-fail test.

## 1. Source text and tokens

### L1. Files, comments and identifiers

Mosaic source is a byte stream read as UTF-8 text. Identifiers and keywords are ASCII:
`[A-Za-z_][A-Za-z0-9_]*`. Non-ASCII bytes are only meaningful inside string/character
literals and comments.

Whitespace is space, tab, newline, carriage return, form feed or vertical tab. `//` runs to
the end of the line. `/* ... */` block comments nest, so `/* a /* b */ c */` is one comment.
Labels start with a single quote followed by an identifier (`'outer`); character literals are
single-quoted single scalars (`'x'`, `'\n'`, `'\u{1F600}'`). The lexer exposes labels
separately from character literals.

**MUST** accept nested block comments, `//` comments, ASCII identifiers and the `c"..."` /
`"..."` / `'...'` literal forms. **MUST** report unterminated block comments, bad numeric
suffixes/bodies, unterminated strings/chars and bad escapes instead of accepting them.

Tests:
- Positive unit: `compiler/front/tests/lexer.cpp` (`Lexer.LexesDeclarationWithReceiver`,
  `Lexer.SeparatesKeywordsFromIdentifiers`, `Lexer.SkipsLineAndNestedBlockComments`,
  `Lexer.PrefersLongestOperator`, `Lexer.DistinguishesCharsFromLabels`),
  `compiler/front/tests/literal.cpp`.
- Compile-fail unit: `compiler/front/tests/lexer.cpp`
  (`Lexer.ReportsUnterminatedBlockComment`, `Lexer.RejectsBadNumbers`,
  `Lexer.ReportsStringProblems`, `Lexer.ReportsCharProblems`),
  `compiler/front/tests/literal.cpp` (`LiteralParse.IntegerOverflowIsReported`,
  `LiteralParse.FloatOutOfRangeIsReported`, `LiteralParse.IntegerSuffixOnFloatIsReported`).
- End-to-end: `compiler/acceptance/programs/formatting.mos` (UTF-8 string/char/float text)
  and `compiler/interp/tests/golden/strings.mos` (string escaping and slicing).

### L2. Keywords, punctuation and operators

The keywords are:

`as`, `attribute`, `break`, `const`, `continue`, `defer`, `distinct`, `else`, `enum`,
`errdefer`, `extend`, `false`, `fn`, `for`, `generator`, `if`, `import`, `in`, `interface`,
`let`, `loop`, `match`, `module`, `mut`, `null`, `pub`, `return`, `self`, `static`,
`struct`, `test`, `true`, `try`, `type`, `unsafe`, `var`, `while`.

Punctuation/operators: `( ) { } [ ] ; , . .. : -> => @`, arithmetic and bitwise operators
`+ - * / % & | ^ ~ ! << >>`, comparisons `== != < <= > >=`, assignment `= += -= *= /= %=
&= |= ^= <<= >>=`, and `&& ||`. The lexer **MUST** choose the longest token first, so
`>>=` is one token and generic closing `>>` is split later by the parser when it is closing
two angle brackets. `_` is a wildcard pattern, not a normal identifier.

Tests:
- Positive: `compiler/front/tests/parser_exprs.cpp`
  (`ParserExprs.BinaryOperatorsAreLeftAssociative`,
  `ParserExprs.BitwiseOperatorsBindTighterThanComparison`,
  `ParserExprs.ClosingGenericsSplitsShiftRight`,
  `ParserExprs.LessThanIsAComparisonWithoutGenericShape`).
- Compile-fail: `compiler/front/tests/parser_recovery.cpp`
  (`ParserRecovery.MissingExpressionDoesNotSwallowFollowingStatements`,
  `ParserRecovery.MissingSemicolonBeforeStatementKeywordKeepsBothStatements`).
- End-to-end: `compiler/acceptance/programs/closures.mos` and
  `compiler/interp/tests/golden/operators.mos`.

### L3. Literals and literal typing

Integer literals are decimal, `0x`/`0X` hex, `0b`/`0B` binary or `0o`/`0O` octal, with
underscores allowed between digits. They fit in 64 bits and may carry a suffix:
`i8 i16 i32 i64 isize u8 u16 u32 u64 usize`. Underscores are not significant.

Float literals use a decimal point or exponent, optionally `f32`/`f64`. An integer suffix
on a float literal is a parse error. `true`/`false` are `bool`; `null` is the null raw
pointer. A normal string literal has type `string_view`; a `c"..."` literal has type
`c_string_view`; a character literal has type `char` (a Unicode scalar value, not a byte and
not a `c_char`). Escapes include `\n \r \t \a \b \f \v \? \\ \" \'`, octal escapes,
`\xNN` and `\u{...}`. Invalid escapes/UTF-8 code points become the replacement character
where the lexer recovers; overflow and malformed numerics are diagnostics.

Unsuffixed integer literals get an inference variable that must resolve to an integer type;
if nothing constrains them they default to `i32`. Unsuffixed floats default to `f64`.
Literal values **MUST** be checked against the inferred or annotated type; an integer literal
that cannot fit that type is `E-TYPE-LITERAL-RANGE`, and negating an unsigned literal is
rejected. There is no implicit conversion between integer widths or between integer and
float.

Tests:
- Positive: `compiler/front/tests/literal.cpp` (`LiteralNumbers.DecimalWithUnderscores`,
  `LiteralNumbers.RadixPrefixes`, `LiteralNumbers.IntegerSuffixes`,
  `LiteralNumbers.U64BoundaryAndOverflow`, `LiteralText.UnicodeEscapesEncodeToUtf8`);
  `compiler/sema/tests/check_infer.cpp` (`Infer.IntegerLiteralDefaultsToI32`,
  `Infer.FloatLiteralDefaultsToF64`, `Infer.SuffixesPickTheType`,
  `Infer.AnnotationDrivesLiteralType`, `Infer.SignedBoundaryLiterals`,
  `Infer.UnsignedBoundaryLiterals`).
- Compile-fail: `compiler/sema/tests/check_infer.cpp`
  (`Infer.LiteralOutOfRangeForAnnotation`, `Infer.LiteralOutOfRangeForSuffix`,
  `Infer.NegatingUnsignedLiteralIsRejected`, `Infer.IntegerLiteralIsNotAFloat`,
  `Infer.FloatLiteralIsNotAnInteger`, `Infer.AnnotationMismatch`).
- End-to-end: `compiler/interp/tests/golden/arithmetic.mos`,
  `compiler/interp/tests/golden/int_edges.mos`, `compiler/interp/tests/golden/wrapping.mos`,
  and `compiler/acceptance/programs/formatting.mos`. Literal checks are also exercised by
  `compiler/interp/tests/traps.cpp` (`Traps.OverflowEdgesOfEveryCheckedOperator`).

## 2. Grammar shape

This is the parse shape an implementation needs to match. It is deliberately flatter than
the tree-sitter grammar; the compiler parser is the source of truth, and tree-sitter has to
track it.

```text
file        = { attribute } [ "module" path ";" { module_attribute } ]
              { import | item } ;
import      = [ "pub" ] "import"
              ( "c" string [ "with" string ] | path )
              [ "as" ident ] [ "strip_prefix" "(" string ")" ] ";" ;
module_attr = "reloadable" | "permissive" ;   (* @reloadable before module, @permissive after *)
item        = [ attribute ] [ "pub" ]
              ( fn | struct | enum | interface | extend | const | type
              | distinct type | test | attribute_decl | generator
              | "extern" string_fn ) ;
fn_decl     = { "static" | "unsafe" | "const" } "fn" ident [ generics ]
              "(" params ")" [ "->" type ] ( block | ";" ) ;
params      = [ receiver { "," param } ] ;
receiver    = "self" | "&" "self" | "&" "mut" "self" ;
param       = ident ":" type [ "=" default_expr ] ;
generics    = "<" generic { "," generic } [ "," ] ">" ;
generic     = "const" ident ":" type | ident [ ":" bounds ] ;
bounds      = type { "+" type } ;
type        = [ "&" [ "mut" ] ] type_atom { "[" expr "]" } ;
type_atom   = path [ "<" generic_arg { "," generic_arg } ">" ]
              | "(" type "," type { "," type } [ "," ] ")"
              | "raw" "<" type ">" | "fn" "(" types ")" [ "->" type ]
              | ident "(" types ")" [ "->" type ] | "self" ;
pattern     = pattern_atom { "|" pattern_atom } ;
pattern_atom= "_" | ident [ "(" patterns ")" | "{" fields [ ".." ] "}" ]
              | literal | "-" number | "&" [ "mut" ] ident
              | "(" pattern { "," pattern } [ "," ] ")" ;
stmt        = "let" pattern [ ":" type ] "=" expr ";" ;
              | "var" pattern [ ":" type ] [ "=" expr ] ";" ;
              | ( "defer" | "errdefer" ) ( block | expr ";" ) ;
              | item | expr ";" | block_like ;
block       = "{" { stmt } [ expr ] "}" ;
```

There is a trailing block argument on calls: `f(a, b) { ... }` or `f(a, b) move { ... }`.
The block may have no parameter list (implicit `it` for one-argument `Fn` bounds) or an
explicit `a, b =>` prefix. `match` arms have `pattern [ "if" expr ] "=>" expr [ "," ]`.
`if`/`while` conditions need no parentheses; braces are required. `let` requires an
initializer, `var` may omit it. `if` and `match` are expressions, and the last expression in
a block without a semicolon is its value. Statements can contain nested items (`fn`,
`struct`, `enum`, `interface`, `extend`, `const`, `type`, `attribute`, `generator`).

**MUST** reject malformed grammar with a recoverable syntax diagnostic. The parser **MUST**
keep parsing after an error so later items are still reported, and **MUST** enforce a nesting
limit rather than crashing on adversarial input.

Tests:
- Positive: `compiler/front/tests/parser_items.cpp` (`ParserItems.*`),
  `compiler/front/tests/parser_stmts.cpp` (`ParserStmts.*`),
  `compiler/front/tests/parser_types.cpp` (`ParserTypes.*`, `ParserPatterns.*`),
  `compiler/front/tests/parser_exprs.cpp` (`ParserExprs.*`),
  `compiler/front/tests/parser_programs.cpp` (`ParserPrograms.*`), and
  `compiler/front/tests/golden/*.mos` (`golden.front.*`).
- Compile-fail: `compiler/front/tests/parser_recovery.cpp` (`ParserRecovery.*`,
  `ParserDepth.*`), especially `ParserRecovery.TwoIndependentErrorsAreBothReported`,
  `ParserRecovery.UnclosedBlockStopsAtNextItemKeyword`,
  `ParserRecovery.StructLiteralInMatchHeadIsRejected`,
  `ParserRecovery.LetWithoutInitializerIsReported`,
  `ParserRecovery.ReceiverMustBeFirstParameter`, and `ParserDepth.DeepParenthesesReportOneDepthError`.
- End-to-end: `compiler/acceptance/programs/tuples.mos`,
  `compiler/acceptance/programs/collections.mos`,
  `compiler/acceptance/programs/closures.mos`; the `acceptance.fmt` CTest runs
  `mosaic fmt --check` over the acceptance sources.

## 3. Modules, imports and visibility

### M1. Files and modules

A source file **SHOULD** start with `module a.b.c;`. A file with no module declaration gets
an implicit module named from its file stem; single-file scripts rely on that. Several files
may declare the same module path and then see each other's private items as one module.
`pub` exports an item to other modules; unexported items are visible only inside their
module. Module paths use `.` segments.

Other native modules are imported as `import a.b.c [as alias];`. The default binding is the
last segment; `as` replaces it. Imports bind a module alias, not individual names. `pub import`
re-exports the imported module's public names. Import cycles across modules **MUST** be
rejected; recursion inside one module is fine. Unknown modules are errors. An import's
configuration and visibility are per-file, not global across the package.

Tests:
- Positive: `compiler/sema/tests/imports.cpp` (`Imports.BindTheLastSegmentAsModuleAlias`,
  `Imports.AliasReplacesTheDefaultName`, `Imports.PublishedImportsReExportPublicNames`,
  `Imports.DiamondIsNotACycle`, `Imports.RecursionInsideOneModuleIsLegal`);
  `compiler/sema/tests/items.cpp` (`Items.FilesOfOneModuleSeeEachOther`,
  `Items.PrivateItemsAreVisibleInsideTheirModule`); end-to-end
  `compiler/acceptance/programs/const_generics.mos` and
  `compiler/acceptance/programs/collections.mos`.
- Compile-fail: `compiler/sema/tests/imports.cpp`
  (`Imports.UnknownModuleSuggestsKnownOne`, `Imports.TwoModuleCycle`,
  `Imports.ThreeModuleCycleNamesTheRoute`, `Imports.AliasConflictsWithItem`,
  `Imports.TwoImportsWithOneName`, `Imports.CImportNeedsAName`),
  `compiler/sema/tests/items.cpp` (`Items.PrivateFunctionFromOtherModule`,
  `Items.PrivateTypeFromOtherModule`, `Items.PrivateMethodFromOtherModule`);
  `compiler/stdlib/tests/unknown_import.mos` and
  `compiler/stdlib/tests/missing_import.mos` (CTest `std.import.*`, expected to fail).
- Interpreter/C/sanitizer: `compiler/acceptance/programs/collections.mos` runs through
  `acceptance.interp.*`, `acceptance.cgen.*` and `acceptance.sanitized.*`.

### M2. Imports of C modules

`import c "header.h" as ns;` binds a namespace `ns` containing the imported C declarations.
Optional `with "file.c"` adds a C source to the build; optional `strip_prefix("pfx_")`
renames imported C symbols by removing that prefix. The C side of this is specified in
`spec/c-interop.md`; the language rule is that C imports are separate namespaces and do not
make C declarations native types by themselves.

Tests:
- Positive: `compiler/c-import/tests/math.mos` (`import_c.check_math`),
  `compiler/c-import/tests/records.mos` (`import_c.check_records`),
  `compiler/c-import/tests/strip_prefix.mos` (`import_c.check_strip_prefix`),
  `compiler/c-import/tests/with_source.mos` (`import_c.check_with_source`).
- Compile-fail: `compiler/c-import/tests/bitfields_reject.mos` and
  `compiler/c-import/tests/callbacks_reject.mos` (`import_c.bitfields_reject`,
  `import_c.callbacks_reject`); `compiler/sema/tests/imports.cpp`
  (`Imports.CNamespaceIsOpaque`, `Imports.CImportNeedsAName`).
- End-to-end: `compiler/c-import/tests/records.mos` runs through interpreter and generated C
  via `import_c.*` (see `compiler/driver/CMakeLists.txt` around lines 145-235).

### M3. C imports and symbols require `unsafe`

In a strict module, calling a raw C function, dereferencing a raw pointer, accessing an
imported mutable C global and using `from_raw`-style constructors **MUST** occur inside
`unsafe { ... }` or an `unsafe fn`. An `@permissive;` module attribute relaxes the raw-C
operation checks in that module, but **MUST NOT** disable type checking, move checking or
borrow checking. A strict module still needs `unsafe` for raw operations even if a module it
imports is permissive.

Tests:
- Positive: `compiler/acceptance/programs/structures_intrusive.mos` (unsafe blocks in a
  real intrusive list), `compiler/sema/tests/check_ops.cpp` (`Unsafe.*`),
  `compiler/driver/tests/permissive.cmake` (`driver.permissive` checks both legacy and
  strict modules).
- Compile-fail: `compiler/acceptance/reject/c_free_without_unsafe.mos`,
  `compiler/acceptance/reject/c_callback_store_without_unsafe.mos`,
  `compiler/acceptance/reject/mem_abandon_requires_unsafe.mos`,
  `compiler/acceptance/reject/structures_deref_without_unsafe.mos`,
  `compiler/acceptance/reject/structures_unlink_without_unsafe.mos`; the owned-buffer
  case in `compiler/driver/tests/permissive.cmake` must still report `E-MOVE-USE`.
- End-to-end: `compiler/acceptance/programs/structures_intrusive.mos` is an acceptance
  program, so it also goes through generated C and ASan/UBSan.

## 4. Items and attributes

### I1. Items share one namespace

At a given scope, functions, types, constants and static methods share one namespace.
Duplicate names in the same scope are an error. There is no overloading: one name, one
signature. Methods are declared inside a struct or in an `extend` block; extension methods
cannot collide with methods already on the type. Fields are separate from methods, and
duplicate fields are errors. Enum variants live under their enum (`Shape.Circle`), not as
free names. `test "name" { ... }` declares a test block checked when tests are built.

Tests:
- Positive: `compiler/sema/tests/items.cpp` (`Items.ExtensionMethodsAreFoundThroughTheType`,
  `Items.EnumVariantsResolveThroughTheEnum`, `Items.ConstantsAndTypeAliasesAreItems`,
  `Items.ArrayLengthResolvesConstants`); `compiler/front/tests/parser_items.cpp`
  (`ParserItems.StructWithFieldsMethodsAndConformance`,
  `ParserItems.EnumVariantsUnitTupleAndStruct`, `ParserItems.Extensions`,
  `ParserItems.TestBlocks`); end-to-end `compiler/acceptance/programs/tuples.mos`.
- Compile-fail: `compiler/sema/tests/items.cpp`
  (`Items.DuplicateFunctionNamesFirstDefinition`, `Items.ItemsShareOneNamespace`,
  `Items.DuplicateVariant`, `Items.DuplicateMethodInStruct`,
  `Items.ExtensionMethodCollidesWithStructMethod`, `Items.DuplicateField`,
  `Items.DuplicateAcrossFilesOfOneModule`), `compiler/sema/tests/check_items.cpp`
  (`Calls.ArityIsChecked`, `Calls.CallingNonFunctions`, `Methods.UnknownMethodWithBlockIsAnError`).
- End-to-end: `compiler/acceptance/programs/collections.mos` and
  `compiler/acceptance/programs/generic_static_interface.mos`.

### I2. Functions, methods and receivers

Function signatures are `fn name<T>(params) -> Ret`, with `-> T` optional for `void`.
Parameter names are required in declarations and calls are by position. Receivers are
`self` (consume), `&self` (shared borrow) or `&mut self` (exclusive borrow), and the receiver
comes first when present. `static fn` methods have no receiver and are called through the
type (`Type.method(...)`). `unsafe fn` requires an unsafe context to call. `const fn` marks a
function the constant evaluator may call. `extern "C" fn name(...) -> ...;` declares a direct
C-ABI function with no body; its body is rejected. An ordinary function with a body is
compiled normally. `@export("c_name")` may expose a non-generic body function with a C
entry point.

Tests:
- Positive: `compiler/front/tests/parser_items.cpp`
  (`ParserItems.FunctionModifiers`, `ParserItems.ReceiverKinds`,
  `ParserItems.FunctionWithGenericsAndBounds`, `ParserItems.FunctionWithoutReturnTypeOrBody`);
  `compiler/sema/tests/check_items.cpp` (`Methods.ReceiversAndReturnTypes`,
  `Methods.StaticFunctions`, `Methods.ConstructorsAsStaticFunctions`,
  `Methods.ExtensionMethods`, `Methods.MethodsThroughReferences`); end-to-end
  `compiler/acceptance/programs/default_arguments.mos` (method defaults) and
  `compiler/acceptance/programs/copy.mos`.
- Compile-fail: `compiler/sema/tests/check_items.cpp`
  (`Functions.ReturnValueMustMatch`, `Functions.MissingReturnValue`,
  `Functions.BareReturnInVoidFunction`, `Methods.UnknownMethodOnUserType`,
  `Methods.UnknownMethodsOnBuiltinTypesAreErrors`);
  `compiler/sema/tests/check_ops.cpp` (`Mutability.AssigningToLetBinding`,
  `Mutability.MutableMethodNeedsMutableReceiver`); `compiler/driver/tests/export_reject.mos`
  (`export_abi.reject`) for export restrictions.
- End-to-end: `compiler/acceptance/programs/const_generics.mos` uses static and instance
  methods on a const-generic struct; `compiler/acceptance/programs/tuples.mos` uses a linear
  static factory and methods.

### I3. Attributes are validated, not ignored

Attributes are `@name` or `@path.name` with optional `(args)`. An attribute **MUST** be a
known compiler intrinsic, a declared library metadata attribute, or a declared generator.
Unknown attributes and malformed arguments are errors. Intrinsics are only legal where they
make sense (for example `@linear` on structs/enums, `@repr(...)` on types, `@export(...)` on
free functions, `@state` on one `@repr(C)` struct per package, `@checkfree`/`@noinline`/
`@used`/`@must_use`/`@deprecated` on functions or fields, `@c_variadic`/`@c_global`/
`@c_symbol`/`@bitfield` for C interop). Module attributes are `@reloadable` before the module
declaration and `@permissive` after it.

Tests:
- Positive: `compiler/sema/tests/check_attributes.cpp`
  (`Attributes.FunctionAttributesAreAccepted`, `Attributes.Deprecated...`),
  `compiler/sema/tests/check_items.cpp` (`Derives.*`, `ModuleAttributes.*`,
  `State.AcceptedOnReprCStruct`), `compiler/acceptance/programs/semantic_meta.mos`
  (`@equality.generate`, `@debug.generate`, `@shape.generate`).
- Compile-fail: `compiler/sema/tests/check_attributes.cpp`
  (`Attributes.UnknownItemAttributeIsRejected`, `Attributes.InlineIsRejected`,
  `Attributes.DeprecatedFieldNeedsOneString`), `compiler/sema/tests/check_items.cpp`
  (`ModuleAttributes.UnknownAttributeIsRejected`, `State.RejectedOnEnums`,
  `State.OnlyOneStructPerPackage`), `compiler/driver/tests/permissive.cmake`
  (`driver.permissive` checks strict/permissive behavior).
- End-to-end: `compiler/acceptance/programs/semantic_meta.mos` and
  `compiler/driver/tests/attributes.cmake` (`driver.attributes.*`, which runs the program
  through generated C and strict C warnings).

### I4. Typed metaprogramming surface

`attribute Name { fields... }` declares typed metadata; `generator name(target: meta.StructInfo) { ... }`
declares a declaration generator. `std.meta` exposes read-only typed reflection and a
builder API. Reflection separates inspect, construct and mutate capabilities. A generator
runs after declaration shapes are known, emits ordinary checked declarations, and is
deterministic. Unknown metadata attributes, missing capabilities, generator cycles and
budget exhaustion are errors; generated code is type/ownership/borrow checked like
handwritten code. `@equality.generate`, `@debug.generate` and `@shape.generate` are
library generators, not compiler magic.

Tests:
- Positive: `compiler/acceptance/programs/semantic_meta.mos` (all three generators plus
  runtime `meta.materialize`), `compiler/acceptance/programs/semantic_meta_capabilities.mos`
  (inspect/construct/mutate permissions), `compiler/sema/tests/golden_runner.cpp`/front
  golden `semantic` cases where present; `compiler/driver/tests/meta_expand.cmake`
  (`driver.meta_expand`).
- Compile-fail: `compiler/acceptance/reject/semantic_meta_bad_metadata.mos`,
  `semantic_meta_missing_construct.mos`, `semantic_meta_missing_eq.mos`,
  `semantic_meta_missing_mutate.mos`, `semantic_meta_generator_cycle.mos`,
  `semantic_meta_declaration_budget.mos`, `semantic_meta_instruction_budget.mos`.
- End-to-end: the two `semantic_meta*` acceptance programs run through interpreter,
  generated C and sanitizer; `compiler/driver/tests/meta_cache.cmake` covers cache
  invalidation.

## 5. Types and values

### T1. Primitive types and prelude types

The primitive types are:

- integers `i8 i16 i32 i64 isize u8 u16 u32 u64 usize` (two's complement, fixed width;
  `isize`/`usize` match the target pointer width);
- floats `f32 f64`;
- `bool` (`true`/`false`), `char` (Unicode scalar), `byte` (a byte-sized integer type);
- `void` and the never type `!`;
- `string_view` (borrowed UTF-8 bytes, fat pointer), `byte_view` (borrowed arbitrary bytes),
  `c_string_view` (NUL-terminated borrowed C string);
- C ABI aliases `c_char c_short c_int c_long c_longlong c_uchar c_ushort c_uint c_ulong
  c_ulonglong c_float c_double c_size`.

The prelude also exposes `string` as a non-`Copy` built-in text type and the owning string
type `std.alloc.string.String<A>`; string literals are `string_view`, not `String<A>`.
`Option<T>`, `Result<T, E>`, `slice<T>`, `slice_mut<T>` and tuples are built-in
parameterized types. `Option` has variants `Some(T)` and `None`; `Result` has `Ok(T)` and
`Err(E)`. `slice<T>`/`slice_mut<T>` are borrowed views; `slice_mut` is not `Copy`.
`Unique<T>`, `Vec<T, A>`, `Map<K, V, A>`, `SlotPool<T>`, `Handle<T>` and `Global` are
prelude/standard owning types.

Tests:
- Positive: `compiler/sema/tests/check_items.cpp` (`Calls.PrintShowsScalarsAndStrings`,
  `Enums.OptionAndResultConstructors`), `compiler/sema/tests/check_infer.cpp`
  (`Infer.CAliasesAreDistinctTypes`, `Infer.CharIsNotCChar`, `Infer.ByteLiteralAnnotation`,
  `Infer.RawAndSliceAnnotations`), `compiler/sema/tests/check_bytes.cpp`
  (`Bytes.ByteViewIsABuiltinType`, `Bytes.IndexingYieldsU8`,
  `Bytes.SlicingYieldsByteView`), `compiler/acceptance/programs/collections.mos`.
- Compile-fail: `compiler/sema/tests/check_infer.cpp` (`Infer.AnnotationMismatch`,
  `Infer.CAliasesAreDistinctTypes` mismatch cases, `Infer.ByteLiteralAnnotation` errors);
  `compiler/sema/tests/check_bytes.cpp` (`Bytes.RejectsImplicitConversion`,
  `Bytes.RequiresUnsafeForUncheckedText`, `Bytes.CannotBePrintedAsText`);
  `compiler/sema/tests/check_items.cpp` (`Types`/`Functions` mismatch cases).
- End-to-end: `compiler/interp/tests/golden/c_string.mos`, `bytes.mos`,
  `strings.mos`, `std_option_result.mos`; acceptance `copy.mos` and `collections.mos`.

### T2. Compound types

`T[N]` is a fixed-size array whose length is a compile-time integer constant of type
`usize` or an integer type. Array literals list elements `[a, b, c]` or repeat one `Copy`
value with `[value; count]` where `count` is a compile-time constant; the value is evaluated
once and copied into every slot. Zero repeats emit a bulk zero fill. Array lengths must be
non-negative and fit the target size.

`&T` and `&mut T` are non-null borrowed references (details in `spec/ownership.md`).
`raw<T>` is a C-style machine pointer; `null` has type `raw<T>` for an inferred `T`.
`slice<T>`/`slice_mut<T>` are pointer+length borrowed views. Tuples `(T, U, ...)` exist for
arity 2 through 8; their fields are `.0`, `.1`, ...; tuple literals `(a, b)` desugar to the
built-in tuple struct and cannot be confused with parenthesized expressions. `distinct type
Meters = f64;` creates a nominal type with the underlying representation; conversions
between underlying and distinct types are explicit; `type Alias = T;` is transparent.
`fn(A, B) -> R` is a raw C-style function pointer type. `Fn(A) -> R` and `FnOnce(A) -> R`
are callable bound types for generic parameters and block arguments. `Self`/`self` in a
method or interface refers to the receiver/implementing type as defined by conformance.

`@repr(C)` structs use the target C layout; `@repr(packed)`, `@repr(align(N))` and
`@repr(union)` exist for C layouts; enums default to an `i32` tag and accept explicit integer
reprs `u8..u64`, `i8..i64`. A packed/aligned layout requires explicit `@repr(C)` and is
checked for sensible alignment. `@repr(C)` on an enum is rejected; use an integer tag.

Tests:
- Positive: `compiler/sema/tests/check_infer.cpp` (`Infer.ArraysInferElementType`,
  `Infer.ArrayLengthUsesConstants`, `Infer.ArrayLengthMustBeConstant`,
  `Infer.ArrayRepeatResolvesElementType`, `Infer.ArrayElementsMustAgree`);
  `compiler/sema/tests/check_tuples.cpp` (`Tuples.LiteralsTypesAndFieldsAgree`,
  `Tuples.ElementTypesAreChecked`, `Tuples.PatternArityIsChecked`);
  `compiler/sema/tests/check_distinct.cpp` (`Distinct.ValuesAreBuiltWithExplicitCasts`,
  `Distinct.OperatorsFollowTheUnderlyingType`);
  `compiler/sema/tests/check_repr.cpp` (`ReprLayout.AcceptsPackedAndAlignedStructs`),
  `compiler/sema/tests/check_enum_repr.cpp` (`EnumRepr.AcceptsEveryIntegerRepresentation`);
  `compiler/acceptance/programs/tuples.mos`,
  `compiler/interp/tests/golden/repr_layout.mos`,
  `compiler/interp/tests/golden/enum_payload_alignment.mos`.
- Compile-fail: `compiler/sema/tests/check_infer.cpp`
  (`Infer.ArrayRepeatRejectsNonCopyElementAfterInference`,
  `Infer.ArrayLengthMustMatchAnnotation`, `Infer.ArrayLengthMustBeConstant`);
  `compiler/sema/tests/check_tuples.cpp` (`Tuples.UnknownFieldIsReported`);
  `compiler/sema/tests/check_distinct.cpp`
  (`Distinct.ImplicitConversionFromTheUnderlyingTypeIsRejected`,
  `Distinct.DifferentDistinctTypesNeverMix`); `compiler/sema/tests/check_repr.cpp`
  (`ReprLayout.RejectsBadAlignValues`, `ReprLayout.RejectsModifiersWithoutC`),
  `compiler/sema/tests/check_enum_repr.cpp` (`EnumRepr.RejectsATagTooSmallForTheVariantCount`).
  Acceptance rejects: `tuple_arity_mismatch.mos`, `tuple_element_mismatch.mos`,
  `tuple_unknown_field.mos`, `const_generic_mismatch.mos`.
- End-to-end: `compiler/acceptance/programs/tuples.mos` and
  `compiler/interp/tests/golden/array_repeat.mos`, `enum_repr.mos`.

### T3. Generic parameters, bounds and const generics

A generic declaration has `<T: Bound + Other, U, const N: usize>`. The `const` parameter
**MUST** have an integer type (`usize`, fixed/foreign integer); any other type is
`E-TYPE-ARRAY-LENGTH`. A type parameter is affine unless bounded by `Linear` or `Copy`;
bounds are checked at use sites and in the body (`T: Ordered` gives `<, <=`, etc.; `T:
Linear` makes `T` linear inside the body; `Copy` and `Linear` cannot both be requested).
Interfaces may be implemented explicitly with `struct S : Interface` or `extend S :
Interface`; implementing an interface requires matching methods/receivers/returns and
generic arity. Generic arguments may be inferred from arguments/return/expected type when
not given; explicit generic arguments are written after the callee name (`f<u8, 4>(x)`).
Wrong arity is `E-TYPE-GENERIC-ARITY`. Generic bodies are checked once against their
bounds, not by delaying errors to instantiation; monomorphization happens after checking.

Const generic arguments can be integer literals, negated numeric literals, const items, simple
constant arithmetic over those, or an enclosing const parameter. Const parameters can be
used as a runtime integer value (`N`), as an array length (`u8[N]`), as an array-repeat count
(`[value; N]`), and can be inferred from an array-valued argument (`first(&values)` infers
`N = 3`). Arithmetic that combines a const parameter with something else inside a *type
length* (for example `u8[N + 1]`) is not supported yet; use a separate const parameter or
helper type. Const parameters are checked for the integer type and must be in bound at the
use site.

Tests:
- Positive: `compiler/sema/tests/check_generics.cpp` (`GenericFunctions.*` positive cases:
  `ClampInfersFromArguments`, `ExplicitTypeArguments`, `BodyUsesBoundOperators`,
  `ConformingStructsSatisfyBounds`, `ParametersAreOpaqueInsideTheBody` where appropriate;
  `Interfaces.*` positive conformance and bounds), `compiler/sema/tests/check_linear.cpp`
  (`Linear.LinearBoundAcceptsLinearArguments`, `Linear.LinearBoundCombinesWithOtherParameters`,
  `Linear.GenericContainersPropagateLinearArguments`), `compiler/acceptance/programs/const_generics.mos`
  (explicit/inferred const arguments, const item and arithmetic argument, methods,
  `u8[N]` and `[value; N]`), `compiler/acceptance/programs/generic_static_interface.mos`.
- Compile-fail: `compiler/sema/tests/check_generics.cpp`
  (`GenericFunctions.ExplicitArgumentCountIsChecked`, `ArgumentsMustAgreeOnT`,
  `BodyRejectsOperatorsWithoutBound`, `BoundIsCheckedAtCallSites`,
  `Interfaces.DeclaredMethodsMustBeImplemented`, `Interfaces.ReceiverMustMatch`,
  `Interfaces.GenericMethodCannotStrengthenItsBounds`), `compiler/sema/tests/check_linear.cpp`
  (`Linear.CopyBoundRejectsLinearArguments`, `Linear.CannotBeCopy`, `Linear.CannotDeclareDrop`),
  acceptance rejects `const_generic_arity.mos`, `const_generic_mismatch.mos`,
  `const_generic_non_integer.mos`.
- End-to-end: `compiler/acceptance/programs/const_generics.mos`,
  `compiler/acceptance/programs/generic_method_on_linear.mos`.

### T4. Default argument values

A parameter may have one trailing default `name: Type = expr`. Parameters without defaults
**MUST** come before parameters with defaults; a non-trailing default is `E-TYPE-DEFAULT`.
Defaults are resolved without parameter locals and **MUST** be one of:

- a literal, optionally a unary-negated numeric literal;
- a `const` item;
- a zero-argument call-site builtin: `src_file()`, `src_line()`, `src_func()`,
  `target_os()`, `target_arch()`, `target_libc()`, `target_triple()`.

Anything else (including calling a helper function or reading another parameter) is
`E-TYPE-DEFAULT`. Defaults are evaluated at the call site if omitted: `src_file()` and
`src_line()` report the caller's file and line, and target builtins report the active build
target. Explicit arguments override defaults. Omitted arguments must be trailing; calling
with too few or too many is checked with `E-TYPE-ARITY`, using the range from the first
default to the full parameter count. This works on free functions, methods and static
methods.

Tests:
- Positive: `compiler/acceptance/programs/default_arguments.mos` (literal/const/negated
  defaults, method default, call-site `src_line`/`src_file`, explicit overrides);
  `compiler/interp/tests/execute.cpp` (`Execute.CallLocationBuiltinsDescribeTheCallSite`).
- Compile-fail: `compiler/acceptance/reject/default_argument_non_trailing.mos`,
  `compiler/acceptance/reject/default_argument_non_constant.mos`; `compiler/sema/tests/check_items.cpp`
  (`Calls.ArityIsChecked`) for wrong counts; `compiler/sema/tests/check_infer.cpp`
  (`Infer.DefaultedLiteralChecksAgainstI32`).
- End-to-end: `compiler/acceptance/programs/default_arguments.mos` runs through interpreter,
  C and sanitizer. Default argument lowering lives in
  `compiler/mir/src/lower/expr/default.cpp`; the interpreter checks call-location builtins in
  `compiler/interp/tests/execute.cpp`.

### T5. Values, type inference and coercions

Every expression has one type. Inference variables are created for unsuffixed numeric
literals, unconstrained `null`, and omitted generic arguments. They unify structurally and
resolve to concrete types before finalization; unresolved variables are `E-TYPE-INFER`.
Integer literals default to `i32`, floats to `f64`, unless context fixes the type first.
There are no implicit numeric widenings, no implicit integer/float conversions, no implicit
borrow-to-value conversions and no implicit `string_view`/`byte_view` conversions. Explicit
`as` casts check their operands: numeric casts are checked at runtime when narrowing or
changing signedness; float-to-int rejects NaN/out-of-range; integer-to-char rejects
surrogates/out-of-range; enum-to-int is allowed; pointer casts and raw dereferences require
`unsafe`; casts between distinct types are explicit. `&mut T` coerces to `&T`; arrays and
mutable slices coerce to slices; `slice_mut<T>` coerces to `slice<T>`. `let` bindings are
immutable; `var` bindings and `&mut` referents are mutable; mutating through `&` is rejected.

Tests:
- Positive: `compiler/sema/tests/check_infer.cpp` (`Infer.LaterUseRefinesLiteralType`,
  `Infer.ArrayElementsMustAgree` positive, `Infer.UnitAndOptionVariantsInferFromContext`,
  `Infer.TypeAliasesAreTransparent`), `compiler/sema/tests/check_ops.cpp`
  (`Operators.ArithmeticKeepsOperandType`, `Operators.UserTypesDispatchThroughMethods`,
  `Operators.CastsBetweenNumbers`, `Mutability.VarBindingsAreMutable`),
  `compiler/interp/tests/execute.cpp` (`Execute.NarrowingCastsKeepInRangeValues`,
  `Execute.WideIntegersRoundTrip`, `Execute.BooleanAndCharacterValues`).
- Compile-fail: `compiler/sema/tests/check_infer.cpp` (`Infer.UninferredLocalIsReported`,
  `Infer.AnnotationMismatch`, `Infer.LiteralOutOfRange...`),
  `compiler/sema/tests/check_ops.cpp` (`Operators.NoImplicitWidening`,
  `Operators.NoImplicitIntegerToFloat`, `Operators.InvalidCasts`,
  `Operators.CannotDereferenceValues`, `Mutability.AssigningToLetBinding`,
  `Mutability.AssigningThroughSharedReference`), `compiler/sema/tests/check_bytes.cpp`
  (`Bytes.RejectsImplicitConversion`, `Bytes.RequiresUnsafeForUncheckedText`), and
  `compiler/interp/tests/traps.cpp` (`Traps.NarrowingCastsCheckTheirRange`,
  `Traps.FloatToIntegerCastsRejectNanAndOutOfRange`,
  `Traps.IntegerToCharRejectsSurrogates`).
- End-to-end: `compiler/interp/tests/golden/arithmetic.mos`, `casts.mos`,
  `wrapping.mos`, `compiler/acceptance/programs/copy.mos`.

## 6. Expressions, control flow and patterns

### C1. Expression evaluation, operators and blocks

Expressions are evaluated left to right. Precedence from loosest to tightest is: assignment
(right associative), range `..`; `||`; `&&`; comparisons `== != < <= > >=`;
`|`; `^`; `&`; shifts `<< >>`; `+ -`; `* / %`; `as` casts; unary `- ! ~ * & &mut &raw mut`;
postfix calls/index/field/method; primary. Bitwise operators bind tighter than comparison
Integer arithmetic is checked: overflow, division by zero,
invalid shifts and negating the minimum trap unless you use `wrapping_add`/`wrapping_sub`/
`wrapping_mul`. Float arithmetic follows IEEE semantics and does not trap on overflow. User
types can participate in arithmetic/order/equality only through the standard interfaces
(`Add`, `Sub`, `Mul`, `Div`, `Rem`, `Ordered`, `Eq` conformances); there are no user-defined
operators. `move(x)` is accepted and marks an explicit ownership transfer; see
`spec/ownership.md` for whether a use moves or copies. `unsafe { ... }` is a block
expression; `if`, `match`, blocks and loops can be expressions; a semicolon discards the
value and a final expression without one is the block's value.

Tests:
- Positive: `compiler/front/tests/parser_exprs.cpp`
  (`ParserExprs.MultiplicationBindsTighterThanAddition`,
  `ParserExprs.AssignmentIsRightAssociativeAndLowest`,
  `ParserExprs.BitwiseOperatorsBindTighterThanComparison`,
  `ParserExprs.CastsBindTighterThanMultiplication`,
  `ParserExprs.UnsafeBlockExpression`, `ParserExprs.IfAndMatchAreExpressions`);
  `compiler/sema/tests/check_ops.cpp` (`Operators.ArithmeticKeepsOperandType`,
  `Operators.BitwiseOperators`, `Operators.LogicalOperatorsNeedBools`,
  `Operators.UserTypesDispatchThroughMethods`), `compiler/acceptance/programs/collections.mos`.
- Compile-fail: `compiler/sema/tests/check_ops.cpp`
  (`Operators.ArithmeticRequiresNumbers`, `Operators.ComparisonOperandsMustMatch`,
  `Operators.BoolsAreNotOrdered`, `Operators.LogicalOperatorsNeedBools`,
  `Operators.UserTypesNeedTheInterfaceAndMethod`, `Operators.InvalidCasts`,
  `Operators.CannotDereferenceValues`); `compiler/interp/tests/traps.cpp`
  (`Traps.OverflowEdgesOfEveryCheckedOperator`, `Traps.DivisionByZeroHasItsOwnMessage`,
  `Traps.IndexingChecksBothArraysAndSlices`, `Traps.SubslicesCheckBothEnds`,
  `Traps.AssertAndUnreachable`).
- End-to-end: `compiler/interp/tests/golden/operators.mos`, `arithmetic.mos`,
  `int_edges.mos`, `wrapping.mos`, `mixed.mos`, and `compiler/acceptance/programs/closures.mos`.

### C2. Control flow and blocks

`if cond { ... } else if ... else { ... }`, `if let pattern = expr { ... } else { ... }`,
`while cond { ... }`, `while let pattern = expr { ... }`, `loop { ... }`,
`for pattern in expr { ... }`, labeled loops `'label: loop { ... }`, `break`/`break 'label`/
`break value`, `continue`/`continue 'label`, and `return [expr]` are supported. `if`
conditions and `while` conditions **MUST** be `bool`; `if`/`match` branches must agree on a
type (or one side diverges); `loop` with `break value` has the break value's type (all breaks
must agree); loops without a break diverge; `break value` is legal only in `loop`, while
`break`/`continue` outside a loop or malformed labels are errors. `for` accepts ranges,
arrays/slices and collections with `as_slice`/`as_slice_mut`, plus any type conforming to
`std.core.iter.Iterator<Item>`; the loop variable has the item type (a reference for
`&vec`/`&mut vec` loops, with the usual borrow rules). `try expr` propagates the error of a
`Result` or returns `None` for `Option`; for `Result` the error type must match or convert
through a `From` conformance, and the enclosing function must return a compatible
`Result` (or `Option` for option propagation). `test "name" { ... }` bodies are type-checked
like functions returning void and only registered in test builds.

Tests:
- Positive: `compiler/sema/tests/check_control.cpp` (`Control.IfElseIfChains`,
  `Control.IfLetBindsPayload`, `Control.WhileLet`, `Control.LoopBreakWithValue`,
  `Control.LabeledJumps`, `Control.ForOverRange`, `Control.ForOverReferencesToCollectionsYieldsReferences`),
  `Try.PropagatesMatchingError`, `Try.ConvertsErrorsThroughFrom`,
  `compiler/sema/tests/check_closures.cpp` (`Closures.ImplicitItNeedsASingleArgument`
  negative + `Closures.BlockParametersComeFromTheFnBound` positive), and
  `compiler/interp/tests/golden/block_scopes.mos`, `block_cleanup.mos`,
  `block_return.mos`, `control`-related sema tests.
- Compile-fail: `compiler/sema/tests/check_control.cpp`
  (`Control.IfConditionMustBeBool`, `Control.IfBranchesMustAgree`,
  `Control.BreakValueOnlyInLoop`, `Control.BreakAndContinueNeedALoop`,
  `Control.ForOverValuesWithoutAnIteratorIsRejected`, `Try.ErrorTypeMismatchIsReported`,
  `Try.OperandMustBeResultOrOption`, `Try.FunctionMustReturnResult`),
  `compiler/sema/tests/check_match.cpp` (`Match.EmptyMatchOnEnumIsNonExhaustive`,
  `Match.MissingVariantsAreListed`), `compiler/acceptance/reject/for_over_value_without_iterator.mos`,
  `for_over_mut_vec_reads_vec.mos`, `while_let_linear_place.mos`,
  `if_let_nested_refutable.mos`.
- End-to-end: `compiler/acceptance/programs/iteration.mos`,
  `compiler/acceptance/programs/linear_if_let.mos`, and `compiler/interp/tests/golden/block_*.mos`.

### C3. Patterns and `match`

Patterns are exhaustive: every enum variant, bool, `Option`/`Result` variant and integer
value must be covered; `_` or a fresh binding covers the rest; integer/string patterns need
a wildcard/binding; guards do not count toward exhaustiveness; unreachable arms and duplicate
arms warn. Patterns include wildcards, bindings (`name`, `mut name`), literals, `&name`/
`&mut name` reference bindings, tuple patterns, tuple/struct enum variant patterns, struct
patterns with field shorthand/renaming/`..`, or-patterns with consistent binding names/types,
and path variants. Matching through a reference peels references and gives bindings the
default mode (shared through `&T`, mutable through `&mut T`, shared dominates nested mutable),
unless an explicit `&`/`&mut` pattern overrides it. Bindings are scoped to their arm/loop
body and must agree in type across or-alternatives. A match arm body can diverge or be a
block; all arm result types join to one type, with diverging arms adopting the other type.
`if let` and `while let` are sugar for a one-arm refutable match and obey the ownership rules
in `spec/ownership.md` when the scrutinee is linear.

Tests:
- Positive: `compiler/sema/tests/check_match.cpp` (`Match.ExhaustiveEnum`,
  `Match.WildcardCoversTheRest`, `Match.OrPatternsCoverSeveralVariants`,
  `Match.BoolExhaustiveness`, `Match.OptionExhaustiveness`, `Match.ResultExhaustiveness`,
  `Match.NestedPatternsAreChecked`, `Match.MatchingThroughReferences`,
  `Match.ReferenceBindingsBorrowTheMatchedPlace`,
  `Match.DefaultBindingThroughOptionReferenceBorrowsPayload`),
  `compiler/sema/tests/patterns.cpp` (`Patterns.*` positive), and
  `compiler/acceptance/programs/tuples.mos`, `linear_if_let.mos`.
- Compile-fail: `compiler/sema/tests/check_match.cpp` (`Match.MissingVariantsAreListed`,
  `Match.GuardedArmsDoNotCount`, `Match.ArmsJoinToACommonType` mismatch cases,
  `Match.ArmTypesMustAgree`, `Match.LiteralPatternTypeMustMatch`,
  `Match.PatternBindingTypes`, `Match.TuplePatternArity`, `Match.StructPatternFields`,
  `Match.OrPatternBindingsMustAgree`), `compiler/sema/tests/patterns.cpp`
  (`Patterns.MisspelledEnumSuggestsClosest`, `Patterns.FunctionIsNotAVariant`),
  acceptance rejects `if_let_nested_refutable.mos`, `while_let_linear_place.mos`.
- End-to-end: `compiler/interp/tests/golden/ref_patterns.mos`, `match` tests in
  `compiler/interp/tests/execute.cpp` (`Execute.MatchOnIntegersAlternativesAndGuards`,
  `Execute.OptionAndResultMatch`), `compiler/acceptance/programs/tuples.mos`.

### C4. Closures and trailing block arguments

A call may carry one trailing block: `f(args) { body }` or `f(args) move { body }`. The
block is an argument for a parameter bounded by `Fn(...)`, `FnOnce(...)`, or a callable
interface bound. A block with no parameter list binds the implicit parameter `it` when the
`Fn` bound has exactly one parameter; explicit parameters are written `a, b => body`. A
block without captures is fine; default capture is by shared/mutable borrow of referenced
locals, and `move` captures by value. Captures are non-escaping: the block can only be used
by the callee while the call is active. A block body has the bound's return type; `return`
inside a block returns from the lexically enclosing function (the early-return protocol is
in `spec/ownership.md`), while `break`/`continue` cannot jump out of a block. A `move` block
that consumes a captured value needs an `FnOnce` bound (and a linear capture also needs
`F: Linear`); a plain `Fn` bound rejects consuming captures. Calling an `FnOnce` parameter
consumes it, so it cannot be called twice. A block parameter is only legal on an `Fn`/`FnOnce`
bound or a callable type parameter, not on a raw function pointer.

Tests:
- Positive: `compiler/sema/tests/check_closures.cpp`
  (`Closures.BlockParametersComeFromTheFnBound`,
  `Closures.NamedParametersAreTypedFromTheBound`,
  `Closures.ReturnTypeFlowsIntoGenericResult`, `Closures.MethodsTakeBlocks`,
  `Closures.BorrowCaptureIsTheDefault`, `Closures.MoveBlocksAreRecorded`,
  `Closures.NestedBlocksCaptureThroughEveryLevel`,
  `Closures.ReturnInsideBlockTargetsTheEnclosingFunction`,
  `Closures.LoopsInsideBlocksStillWork`,
  `Closures.FnOnceBoundAcceptsAMoveBlockWithALinearCapture`),
  `compiler/acceptance/programs/closures.mos`,
  `compiler/acceptance/programs/closure_consumes_linear.mos`,
  `compiler/interp/tests/golden/closures.mos`, and the `block_*` golden cases.
- Compile-fail: `compiler/sema/tests/check_closures.cpp`
  (`Closures.BlockArityMustMatchTheBound`, `Closures.ImplicitItNeedsASingleArgument`,
  `Closures.BodyTypeMustMatchTheReturnType`, `Closures.BlockNeedsAnFnBoundParameter`,
  `Closures.FunctionPointerParametersDoNotTakeBlocks`,
  `Closures.JumpsCannotLeaveABlock`, `Closures.ImmutableCapturesCannotBeAssigned`,
  `Closures.BlockNeedsAParameterSlot`, `Closures.UnboundedGenericsAreNotCallable`),
  acceptance rejects `closure_captures_value_mutated_by_peer.mos`,
  `closure_consumes_borrowed_capture.mos`, `closure_move_capture_then_use.mos`,
  `closure_once_called_twice.mos`, `closure_once_forgets_linear_capture.mos`,
  `closure_once_needs_linear.mos`.
- End-to-end: `compiler/acceptance/programs/closures.mos` and
  `compiler/acceptance/programs/closure_consumes_linear.mos` run through interpreter,
  generated C and sanitizer; `compiler/mir/tests/lower_closures.cpp` checks lowering.

## 7. Errors, failure and traps

### E1. `Result`, `Option`, `try` and unused results

`Result<T, E>` and `Option<T>` are ordinary enums with `Ok`/`Err` and `Some`/`None`
constructors. `try expr` evaluates `expr` once; on `Ok(v)` it yields `v`, on `Err(e)` it
returns `Err(e)` (or converts via a `From` implementation declared in the target error's
module); on `Option`, `Some(v)` yields `v` and `None` returns `None`. A `Result` value that
is ignored as an expression statement **MUST** warn (`W-TYPE-UNUSED-RESULT`); bound values,
returned values and `try` operands do not warn. Function `main` may return `void`, an integer
exit code, or `Result<void, E>`; returning `Err` exits with failure. `Result::unwrap` works
on `Result<T: Linear, E>` when the payload is linear (the `Err` path traps), while
`unwrap_err` requires a linear error; linear combinators in `std` consume their values
exactly once.

Tests:
- Positive: `compiler/sema/tests/check_control.cpp` (`Try.PropagatesMatchingError`,
  `Try.ConvertsErrorsThroughFrom`, `Try.OptionPropagation`, `UnusedResult` tests),
  `compiler/acceptance/programs/result_unwrap_on_linear.mos`,
  `compiler/interp/tests/golden/main_error.mos`, `std_option_result.mos`,
  `compiler/interp/tests/execute.cpp` (`Execute.MainReturnValueBecomesTheExitCode`,
  `Execute.MainReturningAnErrorExitsWithFailure`), `compiler/stdlib/tests/selftest/option_result.mos`.
- Compile-fail: `compiler/sema/tests/check_control.cpp`
  (`Try.ErrorTypeMismatchIsReported`, `Try.FunctionMustReturnResult`,
  `Try.OperandMustBeResultOrOption`, `Try.ResultOfVoid`, `Try.OkWithoutValueNeedsVoid`),
  `compiler/acceptance/reject/result_unwrap_double_consumes.mos`,
  `result_unwrap_leaks_linear.mos`, `result_unwrap_rejects_linear_error.mos`;
  `compiler/acceptance/reject/format_placeholder_count.mos` style checks for warnings
  live in unit tests (`UnusedResult.WarnsOnDiscardedResults`).
- End-to-end: `compiler/acceptance/programs/result_unwrap_on_linear.mos` and
  `compiler/interp/tests/golden/std_option_result.mos`.

### E2. Traps and `defer`

A runtime contract violation traps and aborts the process. That includes faulty bounds or
slices, checked arithmetic overflow/division by zero/bad shift, invalid integer narrowing or
float-to-int cast, `assert(false)`, `unreachable()`, invalid `char` casts and explicit trap
builtins. The trap handler prints a diagnostic with the source location (and can be replaced
via the trap handler hook), but **MUST NOT** return and **MUST NOT** unwind. `defer` and
`errdefer` actions do **NOT** run when a trap aborts. `main` can still finish normally after
`assert`/`unreachable` only if they are not executed. Exact defer ordering and linear rules
are in `spec/ownership.md`.

Tests:
- Positive: `compiler/interp/tests/traps.cpp` (`Traps.EdgesJustInsideTheRangeDoNotTrap`,
  `Traps.ReportNamesTheTrappingStatement`, `Traps.ReportPointsInsideTheCalleeAtTheTrap`,
  `Traps.DefersDoNotRunWhenTheProgramTraps`, `Traps.OutputBeforeATrapIsKept`,
  `Traps.EarlyReturnFromABlockPropagatesThroughTheCallee`),
  `compiler/interp/tests/golden/trap_hook.mos`, `trap_skips_defer.mos`,
  `compiler/acceptance/programs/closures.mos`/`copy.mos`.
- Compile-fail: `compiler/sema/tests/check_items.cpp` (`Functions.MissingReturnValue`,
  `Functions.BareReturnInVoidFunction`), `compiler/sema/tests/check_ops.cpp`
  (`Operators.InvalidCasts`, `Intrinsics.WrappingArithmeticNeedsIntegers`);
  runtime trap tests in `compiler/interp/tests/traps.cpp`
  (`Traps.OverflowEdgesOfEveryCheckedOperator`, `Traps.DivisionByZeroHasItsOwnMessage`,
  `Traps.NegatingTheMinimumTraps`, `Traps.AssertAndUnreachable`) are the negative execution
  side, with matching C behavior in `compiler/cgen/tests/emit.cpp`
  (`Emit.CheckedArithmeticTrapsWithoutGlobalLocationStores`).
- End-to-end: interpreter and generated C are compared by `compiler/acceptance`'s CTest
  matrix and `compiler/cgen/tests/sanitized.cmake`; trap golden cases are checked in both
  interpreter and C where listed in `compiler/driver/CMakeLists.txt`.

## 8. Formatting

### F1. `std.fmt` template rules

Formatting is not a macro in the C-preprocessor sense. `std.fmt` exposes two builtins and a
`Display` interface:

```mosaic
fmt.format(allocator, "template", value1, value2, ...)
fmt.write_fmt(&mut writer, "template", value1, value2, ...)
```

`format` returns `Result<string.String<A>, fmt.FormatError>` where `A: Allocator`;
`write_fmt` returns `Result<usize, io.IoError>` and writes through an `io.Writer` without
building a heap string. Both require `import std.fmt;` in scope. The template **MUST** be a
string literal. Its only placeholder syntax is `{}`; `{{` and `}}` produce literal braces;
any other brace syntax is `E-FMT-FORMAT`. The number of placeholders **MUST** equal the
number of value arguments. Every value **MUST** conform to `fmt.Display`; there is no
implicit formatting for arbitrary structs. `Display` is implemented for all integer types,
floats, `bool`, `char`, `string_view` and `String<A>` in `std.fmt`, and user types can
implement `display<W: io.Writer>(&self, writer: &mut W) -> Result<usize, io.IoError>`.

A good implementation lowers a valid call into literal chunks and `Display` calls over a
single `FormatState<W>` (writer) or `FormatString<A>` (owned string). Do not generate a
fixed family of `write_fmt0`, `write_fmt1`, ... helpers; there is no arity limit, and a
format call with 20 values must work. Literal chunks are written as-is; `Display` writes
bytes to the writer and its count contributes to the total. Writer errors propagate; owned
string formatting maps allocation failure to `FormatError.OutOfMemory` and invalid UTF-8
input to `Invalid`. `{}` has no width/precision/alignment/positional extensions yet.

Tests:
- Positive: `compiler/acceptance/programs/formatting.mos` (15 values, escaped braces,
  all integer widths, bool, char, string_view, floats, custom `Display`, owned `format`,
  writer `write_fmt` with count and rendered bytes),
  `compiler/stdlib/tests/selftest/display.mos` (stdlib Display), and
  `compiler/acceptance/programs/formatting.mos` runs through interpreter, C and sanitizer.
- Compile-fail: `compiler/acceptance/reject/format_non_literal.mos`,
  `format_placeholder_count.mos`, `format_missing_display.mos`; the `std.fmt` requirement
  and compile-time scan live in `compiler/sema/src/check/expr/std_format.cpp` and are
  exercised by these acceptance rejects.
- End-to-end: `compiler/acceptance/programs/formatting.mos`; the owned-string path exercises
  `std/alloc/string.mos` (`try_push_utf8`) and the writer path uses `std/io.mos`.

## 9. Out of scope for v1

These are deliberately not in this spec because the current compiler does not implement
them: explicit lifetime/region syntax, `dyn<Interface>`, `Shared`/`Weak`, safe
self-referential structs, exceptions/unwinding, user-defined operator syntax, function
overloading, C++ import, token-stream macros or mutable compiler plugins. `try` is the
error-propagation operator; a postfix `?` operator is not implemented.

Tests:
- Positive for the supported alternatives: `compiler/acceptance/programs/drop_arena.mos`,
  `compiler/acceptance/programs/result_unwrap_on_linear.mos`,
  `compiler/acceptance/programs/collections.mos`.
- Compile-fail for the reserved lifetime syntax:
  `compiler/front/tests/parser_types.cpp`
  (`ParserTypes.ExplicitLifetimesAreReserved`, `ParserTypes.LifetimeParametersAreReserved`).
- End-to-end: `compiler/stdlib/tests/selftest/*.mos` (interpreter + clang/gcc selftests).

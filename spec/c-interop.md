# Mosaic C interop spec

Mosaic treats existing C headers and C source files as project inputs. You do not rewrite
C declarations in Mosaic syntax; you import a header into a namespace, call its functions
from `unsafe` (or a permissive module), and optionally compile its `.c` files as part of the
build. This file pins down what that import means, how C types and declarations map, how the
build configuration is identified, and what the exported ABI promises.

The contract layer that turns raw C calls into reviewed evidence lives in
`spec/c-contracts.md`. The language-side rules for `import c`, `unsafe` and modules are in
`spec/language.md` and `spec/ownership.md`.

## How the test links work

- `compiler/c-import/tests/*.mos` are imported-C acceptance programs. They are driven by
  `compiler/driver/CMakeLists.txt` as `import_c.*` tests (interpreter and generated C where
  applicable), with `import_c.*_reject` CTest cases for the compile-fail programs.
- `compiler/driver/tests/*.cmake` are driver CMake scripts. They make their own temporary
  projects and build/run both Mosaic and a C consumer.
- `compiler/sema/tests/check_items.cpp`, `check_ops.cpp`, `check_export.cpp` and the
  `CString` tests cover the semantic rules of C types, `unsafe`, `extern "C"` and exports.
- `compiler/acceptance/c_programs/` runs C-using acceptance programs through the C backend
  and sanitizer tests; `compiler/acceptance/programs/` contains portable programs that also
  use imported C support.

## 1. Import syntax and build configuration

### C1. Native C import syntax

A C import is:

```mosaic
import c "path/to/header.h" as alias;
import c "path/to/header.h" with "path/to/source.c" as alias;
import c "path/to/header.h" as alias strip_prefix("prefix_");
```

`header` and `source` are relative to the importing source file or the package root (the
manifest's include directories are also searched). `alias` is the namespace used in Mosaic
(`alias.function()`), and the `as` clause is **MUST** be present for a C import; a bare
`import c "header.h";` is an error. `with "file.c"` adds that C translation unit to the
build. `strip_prefix("...")` maps imported C names by removing the prefix from every
exported name after checking that the mapped name is a valid Mosaic identifier; it does not
change the C symbol itself.

Imports are per file and do not leak through `import` of another Mosaic module unless that
module re-exports them. The compilation configuration is part of an imported C module's
identity. Importing the same header under two different configurations in one build is an
error (`E-C-IMPORT`), not a silent merge; different headers with different configurations
are separate modules. C libraries that define the same macro differently, or use different
C standards, are also `E-C-IMPORT` errors.

Tests:
- Positive: `compiler/c-import/tests/math.mos` (`import_c.check_math`),
  `compiler/c-import/tests/records.mos` (`import_c.check_records`),
  `compiler/c-import/tests/strip_prefix.mos` (`import_c.check_strip_prefix`, plus `import_c.strip_prefix.clang`/`gcc`),
  `compiler/c-import/tests/with_source.mos` (`import_c.check_with_source`), and
  `compiler/c-import/tests/extern_c.mos` (`import_c.check_extern_c`).
- Compile-fail: `compiler/sema/tests/imports.cpp` (`Imports.CImportNeedsAName`,
  `Imports.CNamespaceIsOpaque`); `compiler/c-import/tests/callbacks_reject.mos` and
  `bitfields_reject.mos` (`import_c.callbacks_reject`, `import_c.bitfields_reject`);
  `compiler/driver/tests/c_dependency_config.cmake` exercises avoiding config mismatch
  across dependencies.
- End-to-end: `compiler/acceptance/programs/interpreter_c_call.mos`,
  `compiler/acceptance/programs/via_c_static_state_in_header.mos`, and the c_programs
  `line_reader.mos` / `file_wrapper.mos` / `callback_registry.mos` suites.

### C2. C library manifest entries

A real project can declare C libraries in `mosaic.toml` under `[c.<name>]`:

```toml
[c.native]
headers = ["native.h"]
sources = ["native.c"]
include_dirs = ["."]
defines = ["NATIVE_VALUE=42"]
standard = "c11"
cflags = ["-DNATIVE_EXTRA=2"]
link_flags = ["-lm"]
link_flags_linux = ["-ldl"]
link_flags_windows = ["-lws2_32"]
```

- `headers` lists relative header paths; header-only libraries may omit `sources`.
  `sources` are compiled and linked into the program or library.
- `include_dirs`, `defines` and `cflags` affect both Clang's C parsing/import and the C
  compilation of the units. `standard` is the C language standard (default `c11`).
- `link_flags` are passed to the linker; target-scoped `link_flags_<os>` keys (for example
  `link_flags_linux`, `link_flags_windows`) are selected for the active target and are part
  of the configuration identity. Header-only libraries may still need link flags.
- An imported header's compilation configuration (target triple, sysroot, include paths,
  defines, standard and library flags) is part of its identity and of build/cache keys.
  Changing a define or target cannot reuse an import or object built for the old settings.

Tests:
- Positive: `compiler/driver/tests/project.cmake` (`project.path_dependency` and related
  dependency tests), `compiler/driver/tests/c_dependency_config.cmake`
  (`driver.c_dependency_config`, a dependency C library and parent build),
  `compiler/driver/tests/c_library_flags.cmake` (`driver.c_library_flags`, cflags, link flags,
  target-scoped flags and header-only link flags),
  `compiler/driver/tests/c_import_inspect.cmake` (`driver.c_import_inspect`).
- Compile-fail: `compiler/driver/tests/c_library_flags.cmake` checks that bogus normal and
  target-specific link flags are passed to a failing link rather than ignored;
  `compiler/driver/tests/project.cmake` includes the conflicting C-configuration case
  (`more than one C configuration`); `compiler/driver/tests/c_library_flags.cmake` also
  checks bad profile rejection; `compiler/driver/tests/c_import_inspect.cmake` checks
  unknown alias errors.
- End-to-end: `compiler/driver/tests/cross_targets.cmake` (`driver.cross_targets`) builds
  and audits musl, Windows, glibc, macOS and aarch64 targets when the sysroots are staged.

### C3. Header parsing and declaration mapping

The importer uses Clang to parse each header in its actual compilation context. The
adapter converts Clang ASTs into a Mosaic declaration namespace; Clang types and nodes do
not escape the importer. The mapping is:

- Functions declared in the header become `pub fn` declarations taking/returning mapped C
  types. `main` and names starting with `_` or not valid C identifiers are skipped. A C
  function that is only declared (no inline body or linked definition) can be called, but
  linking fails unless a source/archive provides it.
- `static inline` functions with a usable definition are imported by generating a small C
  call wrapper; `with "file.c"` or a manifest source supplies the definition where needed.
  `extern "C" fn name(...) -> ...;` declares a direct C symbol without importing a namespace
  and must have no body.
- Structs and unions: complete, non-packed records whose fields all map to representable C
  types become `@repr(C)` structs (or `@repr(union)` unions) with `@c.layout(size, align)`
  and quoted field names when needed. Opaque/incomplete records, records with unsupported
  fields (for example volatile, atomic or unmappable types), anonymous or colliding field
  names and packed/bitfield records stay opaque; they may be used through `raw<T>` but not
  instantiated by value. Accessing a missing field is `E-TYPE-UNKNOWN-FIELD`. Padding and
  layout come from the actual target AST, not from Mosaic's own layout guess.
- Bitfields: a complete, non-packed record whose fields are integer/boolean bitfields gets
  `get_<field>()` / `set_<field>()` extension methods backed by generated C accessors, with
  signedness/width/offset from Clang. Packed, aligned, incomplete or anonymous-member
  bitfield records stay opaque; accessing `get_*` on an opaque record is
  `E-TYPE-UNKNOWN-METHOD`. Bitfield accessors are an ABI-facing representation, not a
  general Mosaic field layout.
- Enums: C enum constants become integer constants (preserving the target's signedness and
  values). The C enum type in function signatures currently maps to `c_int`; enum
  declarations also carry `@c.enumeration` metadata for layout. C `typedef` aliases that
  can be represented become `pub type` aliases; aliases to unsupported types are omitted,
  so using their name is an unresolved-name error.
- Global objects: imported global variables (including `static` globals) become accessor
  functions returning a `raw` pointer to the object; callers dereference through `unsafe`.
  Mutable globals are not silently copied into Mosaic values.
- Constants: object-like `#define` macros and enum constants that evaluate to an integer,
  float or text literal become Mosaic constants in the namespace. Self-referential or
  non-constant `#define`s are not emitted as constants.
- Function-like macros: a restricted expression subset is translated into Mosaic functions
  when it is safe and deterministic (parenthesized arithmetic, comparisons, logical
  operators, ternary `?:`, parameter references and integer literals, with C precedence
  preserved). Macros that call functions, refer to unsupported tokens, repeat side-effecting
  parameters or use statements are omitted; referring to an omitted macro is an unresolved
  name, not a silent expansion. Include guards are handled by Clang, not emitted as macros.
- Variadic C functions are callable from `unsafe` with explicit C ABI argument rules; format
  strings passed to known printf-family functions are checked when the function name is
  recognised (`E-FFI-FORMAT`), and passing aggregates/unsupported vararg types is rejected.
- Function pointer parameters/typedefs become `Fn(...) -> ...` / `FnOnce(...)` where the
  pointed-to function is non-variadic and all parameter/return types fit scalar/pointer
  boundaries (aggregates cross function-pointer boundaries by pointer only). Unsupported
  function-pointer typedefs are omitted rather than approximated. Mosaic `fn` values with
  matching signatures can be passed to C callbacks inside `unsafe`; the interpreter implements
  C callbacks through a compiled C trampoline shim.
- Calling a raw imported C function, dereferencing an imported pointer, reading/writing an
  imported global through its raw pointer, and passing/using raw callbacks require `unsafe`
  outside `@permissive` modules. `@permissive` does not weaken ownership/borrow checks.

Tests:
- Functions, types, globals, constants, varargs and callbacks positive:
  `compiler/c-import/tests/math.mos`, `records.mos`, `time.mos`, `callbacks.mos`
  (`import_c.check_callbacks`, `import_c.callbacks_interp`), `strip_prefix.mos`,
  `with_source.mos`, `extern_c.mos`;
  `compiler/driver/tests/c_import_inspect.cmake` checks generated declarations and constants;
  `compiler/c-import/tests/records.expected` includes struct field reads, enum constants,
  function pointers, globals, varargs and `c"..."` C strings.
- Compile-fail: `compiler/c-import/tests/bitfields_reject.mos` (opaque packed struct access),
  `callbacks_reject.mos` (unsupported callback typedef unresolved),
  `compiler/sema/tests/check_ops.cpp` (`Unsafe.*` raw access),
  `compiler/sema/tests/check_programs.cpp` (`CheckPrograms.CVariadicCalls`,
  `CheckPrograms.CVariadicRequiresUnsafe`, `CheckPrograms.CVariadicRejectsAggregates`,
  `CheckPrograms.CVariadicNeedsFixedArguments`, `CheckPrograms.CVariadicFormatStrings`,
  `CheckPrograms.CVariadicFormatMismatch`, `CheckPrograms.CVariadicFormatNeedsMoreArguments`),
  `compiler/sema/tests/check_items.cpp` (`Derives.*`, unsupported C fields),
  `compiler/sema/tests/check_bytes.cpp` (`CString.*` from_raw checks),
  `compiler/driver/tests/c_macro_functions.cmake` (`driver.c_macro_functions`; calls to
  omitted `SQUARE`/`CALL` must fail with `E-RESOLVE-UNRESOLVED`).
- Interpreter/C/sanitizer: `compiler/c-import/tests/*.mos` run through `mosaic run` and
  `--via-c` in `import_c.*` tests; `compiler/c-import/tests/bitfields_interp.mos` checks
  bitfield accessors in the interpreter; `compiler/acceptance/c_programs/callback_registry.mos`
  checks C callback registration in both interpreter (compiled shim) and C backend;
  `compiler/acceptance/programs/interpreter_c_call.mos` runs in the normal acceptance matrix.

### C4. C type mapping

The importer maps C types to Mosaic types as follows (qualifiers such as `const` and
`restrict` are dropped from pointer targets because Mosaic has no `*const T` and they do not
change the callback ABI; `volatile` and `_Atomic` pointees are rejected rather than dropped):

| C type | Mosaic view |
|---|---|
| `char` (signed or unsigned) | `c_char` |
| `signed char` / `unsigned char` | `i8` / `u8` |
| `short` / `unsigned short` | `c_short` / `c_ushort` |
| `int` / `unsigned int` | `c_int` / `c_uint` |
| `long` / `unsigned long` | `c_long` / `c_ulong` |
| `long long` / `unsigned long long` | `c_longlong` / `c_ulonglong` |
| `float` / `double` | `c_float` / `c_double` |
| `void` | `void` |
| `_Bool` | `bool` |
| `T*` | `raw<T>` (`void*` is `raw<void>`) |
| `T*` where `T` is a record | `raw<ImportedRecord>` |
| function pointer | `Fn(params) -> ret` (bounded callback type; see C3) |
| fixed-size array `T[N]` | `MosaicType[N]` for record fields and globals |
| `struct`/`union` record | imported record type or opaque type |
| C `enum` used as a type | `c_int` (current importer); enumerators become integer constants |
| typedef alias | `pub type` alias when representable, otherwise absent |
| `size_t`/`ptrdiff_t` | through their C `typedef` alias when representable; `c_size` is the compiler's C `size_t` ABI type |

There is **no** implicit conversion from a C `char*`/`raw<c_char>` to `string_view` or a
Mosaic `String`; use `c_string_view`/`from_raw` or an explicit validated view constructor.
`c_string_view` is a borrowed NUL-terminated view, not an owning string, and a `raw<T>`
never becomes `&T` implicitly. `null` is the null raw pointer. C integer aliases remain
distinct from fixed-width Mosaic integers (`c_int` is not `i32` syntactically even if the
target has the same width), so mixing them requires an explicit cast.

Tests:
- Positive: `compiler/c-import/tests/records.mos` exercises all builtin scalar mappings,
  enums, typedefs, structs, pointers, function pointers, varargs and `c"..."`; `time.mos`
  and `math.mos` cover libc functions and doubles; `compiler/sema/tests/check_infer.cpp`
  (`Infer.CAliasesAreDistinctTypes`, `Infer.CharIsNotCChar`) covers distinctness;
  `compiler/interp/tests/golden/c_string.mos` covers `c_string_view` alias/lifetime.
- Compile-fail: `compiler/sema/tests/check_c_string.cpp`
  (`CString.FromRawRequiresUnsafe`, `CString.FromRawChecksThePointerType`,
  `CString.FromRawChecksArity`), `compiler/sema/tests/check_ops.cpp`
  (`Operators.CastsOfCAliases`, `Operators.CannotDereferenceValues`),
  `compiler/sema/tests/check_bytes.cpp` (`Bytes.RejectsImplicitConversion`,
  `Bytes.RequiresUnsafeForUncheckedText`).
- End-to-end: `compiler/c-import/tests/records.mos`, `callbacks.mos`, `bitfields.mos` and
  `unions.mos` run through interpreter and generated C (`import_c.*` tests); `records.expected`
  checks the printed values.

## 2. Raw C calls, `unsafe` and trust

### C5. Calling imported C is untrusted by default

An imported C function has raw trust: the compiler knows its ABI and type, but not its
ownership, lifetime, nullability or failure behavior. Calling it, reading/writing pointers
returned from it and passing callbacks through raw C **MUST** occur inside `unsafe` or an
`unsafe fn` in a strict module (`E-TYPE-UNSAFE` otherwise). A `@permissive;` module may omit
`unsafe` for raw C operations in that module, but it is labelled untrusted in
`--trust-report` and strict modules still cannot use its unsafe operations without an
`unsafe` context. `@permissive` never weakens ownership, move or borrow checking. Code inside
`unsafe` still gets type checking, move checking and borrow checking for safe values. A
`pub fn` that performs raw C calls inside its own `unsafe` block is a safe wrapper only in the
sense that its Mosaic signature is checked; its safety still depends on the foreign behavior
and any contract used.

Tests:
- Positive: `compiler/sema/tests/check_ops.cpp`
  (`Unsafe.StrictModuleStillNeedsUnsafe` is negative; positive
  `Unsafe.UnsafeBlockAllowsRawDereference`, `Unsafe.UnsafeFunctionAllowsRawDereference`,
  `Unsafe.UnsafeMethodCalls`, `Unsafe.ModuleAttributeValidation`,
  `Unsafe.PermissiveModuleAllowsRawOperations`); `compiler/driver/tests/permissive.cmake`
  (`driver.permissive`); `compiler/driver/tests/trust_report.cmake` (`driver.trust_report`).
- Compile-fail: `compiler/acceptance/reject/c_free_without_unsafe.mos`,
  `c_callback_store_without_unsafe.mos`, `mem_abandon_requires_unsafe.mos`,
  `structures_deref_without_unsafe.mos`; `compiler/sema/tests/check_ops.cpp`
  (`Unsafe.RawDereferenceNeedsUnsafe`, `Unsafe.StrictModuleStillNeedsUnsafe`,
  `Unsafe.CallingUnsafeFunction`, `Unsafe.UnsafeDoesNotLeakOutOfTheBlock`,
  `Unsafe.IntegerToPointerCastNeedsUnsafe`); `compiler/driver/tests/permissive.cmake`
  expects `E-MOVE-USE` for moving in a permissive module and `E-TYPE-UNSAFE` for a strict
  raw dereference.
- Interpreter/C/sanitizer: `compiler/acceptance/programs/structures_intrusive.mos` and
  `compiler/acceptance/c_programs/file_wrapper.mos` run through both backends and
  sanitizers; C callbacks run through the compiled foreign shim in
  `compiler/acceptance/c_programs/callback_registry.mos`.

### C6. C diagnostics and import errors

C parse/preprocessor errors **MUST** be reported with the original C source location, include
chain/macro origin where available, target defines and the Mosaic import site; they are
diagnostics, not silently patched headers. C compilation errors from a `with` source or
manifest source are reported with the build context and do not get swallowed. Unsupported C
constructs are rejected or left opaque with a clear diagnostic; a declaration that cannot be
mapped is not mapped to the wrong type. `mosaic c-import inspect <alias|header>` prints the
generated Mosaic declarations without building the program; missing aliases and unknown
headers fail with a diagnostic naming the missing library or header. `mosaic c-import compdb`
writes a `compile_commands.json` matching the actual C configuration for `clangd`/editors.

Tests:
- Positive: `compiler/driver/tests/c_import_inspect.cmake` (`driver.c_import_inspect` —
  inspect by alias/header, generated function/constant strings);
  `compiler/driver/tests/c_library_flags.cmake` checks `mosaic c-import compdb` contains the
  active `cflags` and includes.
- Compile-fail: `compiler/driver/tests/c_import_inspect.cmake` (unknown alias error);
  `compiler/driver/tests/c_analyze.cmake` (missing C file/parse errors);
  `compiler/c-import/tests/bitfields_reject.mos`, `callbacks_reject.mos`;
  `compiler/driver/tests/c_macro_functions.cmake` (omitted macros fail unresolved).
- End-to-end: `compiler/driver/tests/cross_targets.cmake` runs cross-target builds and
  `mosaic audit`; `compiler/driver/tests/c_units.cmake` checks batch/single/whole C
  emission; `compiler/driver/tests/source_maps.cmake` checks line mapping in generated C.

## 3. Exported ABI

### C7. `@export` and the C ABI boundary

`@export("symbol")` on a free `pub fn` with a body exposes `symbol` with the target C ABI.
The function **MUST** be non-generic, non-method (no receiver), non-`c_variadic` (unless
declared with the C-variadic attribute) and have an exportable signature; `mosaic emit-header`
generates the matching C header and `mosaic emit-c --library` emits the implementation. The
exported signature maps:

- integer/float types, `bool` (as `uint8_t`/C `_Bool` per header), `char` (as `uint32_t`),
  `usize`/`isize` and `c_*` types to their corresponding C types;
- `&T`/`&mut T` to `T*` (non-null by contract), `raw<T>` to `T*`, `Option<&T>` and
  `Option<&mut T>` to nullable `T*`;
- `slice<T>`/`slice_mut<T>` to a named `@repr(C)` pair `{ T* ptr; size_t len; }` when `T` is
  a scalar/pointer-compatible element; `string_view`/`byte_view` to `{ const uint8_t* ptr;
  size_t len; }` structs; `c_string_view` to `const char*`;
- `Option<T>` and `Result<T, E>` by value when `T`/`E` are scalar or `@repr(C)` struct
  payloads (nested `Option`/`Result` and slices/strings as payloads are rejected);
- `@repr(C)` structs by value, and enums (payload-free or with scalar/pointer/`@repr(C)`
  struct payloads) using the declared tag representation; enums default to `i32` and must
  declare an explicit integer `@repr` for export;
- `@repr(packed)`/`@repr(align)` layouts and packed structs require the `extensions` C
  profile; the portable profile rejects them;
- plain structs without `@repr(C)`, generics, closures, owning types (`String`, `Vec`,
  `Unique`, etc.), unsupported arrays, function pointers and unions are rejected as exports
  (`E-TYPE-EXPORT` / `E-TYPE-REPR`). A pointer to `string_view`/`byte_view` is rejected;
  pass views by value. A `@repr(C)` struct cannot contain `string`/slice/view fields or
  nested enums; use raw pointers or opaque handles instead.

Every exported C header **MUST** include `static_assert`s for sizes/alignments/offsets of
exported aggregate wrappers and structs. Exporting is representation compatibility, not
ownership or lifetime: ownership transfer, borrowed pointers and release must be stated by
the API/contract; there is no automatic unwinding across the boundary and traps abort. Pass
owning/resource types as opaque `raw` handles plus explicit create/destroy exports. Aggregate
by-value exports are only accepted on targets whose ABI is covered by the conformance matrix;
an untested target rejects them rather than guessing.

Tests:
- Positive: `compiler/cgen/tests/emit_exports.cpp` (`Emit.ExportsLowerSlicesAndStrings`,
  `Emit.ExportsByteViews`, `Emit.ExportsOptionReferencesAsNullPointers`,
  `Emit.ExportsPayloadFreeEnumsAndVoidPointers`, `Emit.ExportsEnumsWithDeclaredTagReprs`,
  `Emit.ExportsEnumsWithPayloads`, `Emit.ExportsReprCStructs`,
  `Emit.ExportsOptionAndResultValues`, `Emit.HeaderDescribesExports`); `compiler/driver/tests/export_abi.cmake`
  (`export_abi.clang`/`export_abi.gcc`, builds a real C consumer against `lib.c` + `lib.h`);
  `compiler/driver/tests/export_abi_target.cmake` (`driver.export_abi_target` accepts pointer
  `Option` on a cross target and rejects untested aggregate exports);
  `compiler/driver/tests/export_abi.cmake` checks packed/aligned layouts with
  `export_repr.<cc>`.
- Compile-fail: `compiler/driver/tests/export_reject.mos` and `.expected` (`export_abi.reject`:
  plain struct, bad enum payload types, packed/alias restrictions, `string_view` pointer,
  etc.); `compiler/sema/tests/check_export.cpp` (`Export.RejectsUnsupportedTypes`,
  `Export.RejectsBadReprArguments`, `Export.PlainStructsStayRejected`,
  `Export.RejectsGenericAndMethod`, `Export.RejectsMalformedAttributes`,
  `Export.RejectsDistinctUnsupportedUnderlying`); `compiler/sema/tests/check_repr.cpp`
  (`ReprLayout.RejectsBadAlignValues`, `ReprLayout.RejectsModifiersWithoutC`).
- Interpreter/C/sanitizer: `compiler/driver/tests/export_abi.cmake` compiles Mosaic to C, builds a C
  consumer and runs it against the C output; `compiler/driver/tests/export_repr.cmake` and
  `compiler/driver/tests/export_abi.cmake` cover C11 `-Wall -Wextra -Werror -pedantic` consumers; the
  portable profile is also checked by `compiler/cgen/tests/emit.cpp`
  (`Emit.PortableProfileAvoidsUnguardedExtensions`, `Emit.ExtensionProfileOptsIntoCompilerExtensions`)
  and `compiler/driver/tests/attributes.cmake`.

### C8. Portable C profile and target consistency

The default generated C **MUST** stay in the portable C11 profile: no unguarded
compiler-specific attributes, no computed goto, no VLAs, no `_Atomic`/GNU extensions unless
the `extensions` C profile is explicitly selected with `--c-profile extensions` (or a
manifest/profile setting). Target triple, sysroot, C standard, defines, include paths and
compiler version are captured together for both C imports and generated C compilation so
layouts cannot diverge. `mosaic emit-c` supports whole-program, batched (`--c-units batch`,
default size 16 where configured) and per-function modes; the emitted C must be
deterministic across job counts and identical for clean and cached builds. `mosaic build
--timings` and C unit tests enforce the cache and no-change rebuild gates. `mosaic audit`
reports architecture, format, dynamic dependencies, minimum libc/macOS version and RPATH;
`mosaic doctor` reports prerequisites and target toolchain health.

Tests:
- Positive: `compiler/cgen/tests/emit.cpp`
  (`Emit.PortableProfileAvoidsUnguardedExtensions`,
  `Emit.ExtensionProfileOptsIntoCompilerExtensions`, `Emit.IsDeterministic`,
  `Emit.LineDirectivesFollowSource`, `Emit.StateAbiAppearsInMonolithicAndSplit`),
  `compiler/driver/tests/attributes.cmake` (`driver.attributes.*` compiles the portable text
  with strict C flags and checks extensions under `--c-profile extensions`),
  `compiler/driver/tests/c_units.cmake` (`driver.c_units`),
  `compiler/driver/tests/cross_targets.cmake` (`driver.cross_targets`),
  `compiler/driver/tests/audit_cc.cmake` (`driver.audit_cc`), and
  `compiler/driver/tests/split_c.cmake`.
- Compile-fail: `compiler/driver/tests/profile.cmake` (`driver.profile` rejects a core
  package importing `std.thread`/`std.sync.channel` or hosted modules);
  `compiler/cgen/tests/emit.cpp` (`Emit.PortableProfileRejectsPackedStructs`) rejects packed
  layouts in the portable profile;
  `compiler/driver/tests/audit_cc.cmake` rejects malformed binaries;
  `compiler/cgen/tests/emit.cpp` (`Emit.ExportWrappersCarryFunctionAttributes` /
  `Emit.MissingMainIsAnError`).
- End-to-end: `compiler/driver/tests/incremental_gates.cmake`
  (`driver.incremental_gates`) checks no-change rebuilds, body edits and deterministic cache
  keys; `compiler/driver/tests/function_cache.cmake` checks per-function C cache reuse;
  `compiler/acceptance/CMakeLists.txt` runs portable acceptance programs through clang, gcc,
  tcc, ASan/UBSan and deterministic golden C targets.

### C9. Build cache and dependency identity

A build **MUST** key its cached imports, generated C and objects on compiler version/build,
target triple, C profile, C compiler version/flags, manifest C configuration, source content
hash, imported module interface hashes and reviewed contract hashes. A context change (for
example a different `cflags`, define, target or header config) **MUST NOT** reuse a prior
import, generated C unit or object. Identical inputs at any `--jobs` count **MUST** yield
byte-identical C and deterministic diagnostics; a cache hit **MUST** produce the same program
output as a clean build. C object caches must account for the actual C compiler command line
including batch boundaries; module summaries are invalidated when the AST/codec schema or
semantic version changes.

Tests:
- Positive: `compiler/driver/tests/cache.cmake` (`driver.cache`),
  `compiler/driver/tests/incremental_gates.cmake` (`driver.incremental_gates`),
  `compiler/driver/tests/function_cache.cmake` (`driver.function_cache`),
  `compiler/driver/tests/c_contract.cmake` (contract hash change forces new generated C/object
  cache entries and still builds/runs), `compiler/cgen/tests/determinism.cmake`
  (`golden.cgen.determinism.*`), and `compiler/driver/tests/c_units.cmake`.
- Compile-fail: `compiler/driver/tests/incremental_gates.cmake` includes corrupt/truncated
  summary recovery checks (old `MOSSUM`/`MOSAST` formats are rejected and regenerated, see
  `compiler/driver/tests/incremental_gates.cmake` around the `MOSSUM`/`MOSAST` assertions);
  `compiler/driver/tests/cache.cmake` checks corrupted cache entries are detected and
  replaced; `compiler/front/tests/ast_codec.cpp` (`AstCodec.RejectsTruncatedAndCorruptBytes`).
- End-to-end: `compiler/driver/tests/incremental_gates.cmake` compares clean versus cached
  builds and C outputs; `compiler/driver/tests/c_dependency_config.cmake` runs a dependency
  C build; `compiler/driver/tests/c_library_flags.cmake` runs a cflags build and checks the
  compile database.

# Mosaic C contracts spec

Mosaic knows the ABI of an imported C function from its header. It does not know whether
`sqlite3_close` leaves the connection open on `SQLITE_BUSY`, whether an output pointer may be
non-null on failure, or who owns a returned handle. A C contract is the reviewed statement
that fills that gap. A contract is an assumption about the foreign implementation, not a
proof of it; the compiler has to show that assumption in the trust report and in diagnostics.

This file specifies the `.mosc` contract language as implemented, how contracts are
resolved and hashed, what each trust label means, which protocol shapes the current language
can model, and what the C analyzer may claim. The C import and type mapping rules are in
`spec/c-interop.md`; C trust boundaries in the language are in `spec/ownership.md`.

There is no separate state-machine keyword in `.mosc` yet. Resource protocols are written as
arg/result roles plus conditional effects (`closed`, `still_open`, `owns`, `initializes`,
`releases`) in `ensures` clauses. Adding new effect names is a versioned extension, not a
silent compiler guess.

## How the test links work

- `compiler/driver/tests/c_contract.cmake` (`driver.c_contract`) is the main contract suite.
  It copies the fixture at `compiler/acceptance/c_contracts/sqlite_like/`, checks reviewed
  and inferred contracts, precedence and conflicts, inference, `c-analyze` integration,
  trust report, MCP trust report, cache invalidation and the built application. Positive and
  negative assertions live in that one script; each rule below points at the relevant
  section or assertion name.
- `compiler/driver/tests/lsp_contracts.cmake` (`lsp.contracts`) checks contract diagnostics
  and the edit action in the language server.
- `compiler/driver/tests/c_analyze.cmake` (`driver.c_analyze`) includes the analyzer UAF
  suite `compiler/driver/tests/c_analyze_uaf.cmake`; `compiler/driver/tests/lsp_c_analyze.cmake`
  (`lsp.c_analyzer`) covers the editor analyzer findings and evidence classes.
- `compiler/driver/tests/trust_report.cmake` and `compiler/driver/tests/permissive.cmake`
  cover trust reporting and strict/permissive modules.
- The C contract checker itself is implemented in `compiler/c-contract/src/`; the analyzer
  that consumes contracts is in `compiler/c-analyze/src/`.

## 1. Contract file grammar

### CT1. File and top-level blocks

A `.mosc` file is zero or more contract blocks. A block starts with `contract <name> {` and
ends with `}`. Contract names in one file **MUST** be unique; a duplicate is
`E-CONTRACT-DUPLICATE`. A block contains metadata statements, `constant` declarations and
`fn` blocks. Any other member is `E-CONTRACT-SYNTAX`. A block with no `fn` blocks parses but
produces warning `W-CONTRACT-EMPTY`. Lexing/parsing errors are `E-CONTRACT-SYNTAX` and a
contract with any error is not usable by the analyzer.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` (`driver.c_contract`: reviewed fixture
  and inferred variant both parse and print `contract sqlite_like ... hash=... functions=2`);
  fixture `compiler/acceptance/c_contracts/sqlite_like/contracts/sqlite_like.mosc`.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` duplicate constant case expects
  `E-CONTRACT-DUPLICATE`; syntax case (`result: ;`) expects `E-CONTRACT-SYNTAX` and checks
  diagnostics are stable across runs; unknown member/role/effect and missing-result checks
  are in the same script and `compiler/c-contract/src/parser.cpp`.
- End-to-end: `compiler/driver/tests/c_contract.cmake` builds the fixture package with the
  contract, runs `trust --trust-report`, `c-analyze` JSON and the built application. The
  contract fixture also compiles/links `src/sqlite_like.c` through the C import/build path.

### CT2. Metadata and provenance

The metadata statements are:

```mosc
source "include/sqlite_like.h";
version "1.0.0";
target "host";
provenance reviewed;        // or: provenance inferred;
reviewed_by "name";
evidence "why this is trusted";
```

`source`, `version`, `target`, `reviewed_by` and `evidence` take one string literal followed
by `;`. `provenance` takes `reviewed` or `inferred` followed by `;`; any other word is
`E-CONTRACT-BAD-PROVENANCE`. Duplicate metadata keys (including duplicate `provenance`) are
`E-CONTRACT-DUPLICATE`. If `provenance` is omitted, it defaults to `inferred`. Metadata
strings are part of the contract hash. A reviewed contract **SHOULD** carry `reviewed_by`
and `evidence`; the current parser does not reject a reviewed block without them, so review
tooling and trust report readers should surface missing evidence rather than assuming it was
provided. `target` is descriptive metadata (`"host"` in the fixture) and does not silently
change which C functions are checked.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` reviewed fixture
  (`provenance reviewed; reviewed_by "acceptance"; evidence "...";`) prints
  `[reviewed] contracted-safe=yes`; inferred variant prints `[inferred] contracted-safe=no`.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` checks
  `E-CONTRACT-BAD-PROVENANCE` via parser code and duplicate metadata assertions in
  `compiler/c-contract/src/parser.cpp`; syntax/duplicate cases in that CMake script exit
  nonzero. `compiler/driver/tests/lsp_contracts.cmake` checks duplicate constant diagnostics
  in the editor path.
- End-to-end: `compiler/driver/tests/c_contract.cmake` changes `version` from `1.0.0` to
  `1.0.1`, sees a new contract hash, and checks that generated C/object cache entries grow
  and the rebuilt application still runs; MCP `trust_report` returns the same provenance and
  hash fields.

### CT3. Constants, function blocks and argument facts

`constant NAME = <integer>;` declares an integer constant usable in conditions. Duplicate
constant names in one block are `E-CONTRACT-DUPLICATE`; names are checked against the block's
constants when validating `requires`/`ensures` conditions (`E-CONTRACT-UNKNOWN-CONSTANT`).

A function block is `fn <name> { ... }` and contains `arg(i): <fact>;`, one `result:
<fact>;`, and zero or more `requires(...): effect(...);` / `ensures(...): effect(...);`
lines. Argument indices **MUST** be non-negative and contiguous starting at 0; a gap is
`E-CONTRACT-ARG-GAP`, a duplicate index is `E-CONTRACT-DUPLICATE`. A function **MUST** have
exactly one `result` line; missing it is `E-CONTRACT-MISSING-RESULT`. Duplicate function
names in a block are `E-CONTRACT-DUPLICATE`.

Facts are a role name with optional parenthesized parameters (`ident`, string or integer):
`borrowed`, `borrowed_handle`, `borrowed_exclusive_handle`, `owned_handle`, `out_handle`,
`out_nullable_handle`, `out_pointer`, `out_initialized`, `c_string`, `c_string_view`,
`status_code`, `scalar`, `raw_pointer`, `void`. Unknown names are `E-CONTRACT-UNKNOWN-ROLE`.
Parameter-count rules are checked (`E-CONTRACT-BAD-ROLE`): handle roles need exactly one
handle type parameter, `out_pointer`/`raw_pointer`/`borrowed`/`status_code`/`scalar` take at
most one, `c_string`/`c_string_view` take at most three, `void` as a result takes no
parameters. Role parameters are descriptive metadata (for example `borrowed_exclusive_handle
(sqlite_like)`); their spelling is part of the hash and signature validation, not a new type
system.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` checks the fixture's
  `SQLITE_OK`/`SQLITE_BUSY` constants, two function blocks, `arg(0)`/`arg(1)`/`result`
  facts and `ensures` clauses; `c-contract infer` output includes inferred constants and
  argument roles.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` duplicate constant case
  (`E-CONTRACT-DUPLICATE` duplicate constant `A`), unknown constant case
  (`E-CONTRACT-UNKNOWN-CONSTANT` `MISSING`), syntax case (`result: ;`), plus the parser's
  `E-CONTRACT-ARG-GAP`, `E-CONTRACT-MISSING-RESULT`, `E-CONTRACT-UNKNOWN-ROLE`,
  `E-CONTRACT-BAD-ROLE` checks in `compiler/c-contract/src/parser.cpp`/`validate.cpp`.
  `compiler/driver/tests/c_contract.cmake` also feeds a `.mosc` with mismatched
  `borrowed_exclusive_handle` versus C signature and expects a contract/signature
  incompatibility failure.
- End-to-end: `compiler/driver/tests/c_contract.cmake` runs `c-analyze --contract
  sqlite_like.mosc` against `src/sqlite_like.c`, finds `CA200` only for the ignored close and
  not for the checked close, and builds/runs `src/main.mos` with the C source.

### CT4. Conditions and effects

A `requires(condition): effect(place);` is a precondition; an `ensures(condition):
effect(place);` is a postcondition. Conditions are comparisons over:

- `result`, `arg(i)`, `*arg(i)` (dereference an output-pointer argument), `null`, integer
  literals, and declared contract constants.

Comparisons are `== != < <= > >=`. Conditions combine with `!`, `&&`, `||` and parentheses;
`&&` binds tighter than `||`, and comparisons are atoms. `true`/`false` are not accepted as
bare condition operands (write an explicit comparison); unknown constants are
`E-CONTRACT-UNKNOWN-CONSTANT`; out-of-range argument indices are `E-CONTRACT-ARG-INDEX`.
Duplicate `requires`/`ensures` clauses with the same canonical condition and effect are
`E-CONTRACT-DUPLICATE`.

Effects are `owns(place)`, `releases(place)` (alias `frees(place)`), `closed(place)`,
`still_open(place)` and `initializes(place)`. A place is `result`, `arg(i)` or `*arg(i)`.
Unknown effect names are `E-CONTRACT-UNKNOWN-EFFECT`; the parser errors on unknown places
and missing semicolons.

The fixture uses the minimal SQLite-style protocol:

```mosc
fn sqlite_like_open {
    arg(0): c_string(utf8, nul_terminated);
    arg(1): out_nullable_handle(sqlite_like);
    result: status_code;
    ensures(result == SQLITE_OK): owns(*arg(1));
    ensures(result != SQLITE_OK && *arg(1) != null): initializes(*arg(1));
}
fn sqlite_like_close {
    arg(0): borrowed_exclusive_handle(sqlite_like);
    result: status_code;
    ensures(result == SQLITE_OK): closed(arg(0));
    ensures(result != SQLITE_OK): still_open(arg(0));
}
```

`closed` and `still_open` model the two post-states of a close operation. `has_conditional_
release()` (used by the analyzer) treats any `ensures` with `closed`/`still_open` or a
non-trivial `releases` condition as a conditional release call: if the caller ignores the
result of such a function, that is a `CA200` warning. `owns`/`initializes` describe handle
ownership and nullable output initialization; they do not by themselves create a new
state-machine type. A caller still has to branch on the status and handle the still-open
case in Mosaic code, usually with a linear handle type as in the fixture's `main.mos`.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` checks both `ensures` clauses,
  `c-analyze` reports `CA200` for `ignored_close` with `evidence` `reviewed`, contract name
  `sqlite_like`, contract hash matching `c-contract check`, at least two supporting
  locations including an `ensures` role, and does **not** report `CA200` for `checked_close`.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` checks unknown constants,
  duplicate clauses/constants, syntax errors, and bad role/signature shapes;
  `compiler/c-contract/src/validate.cpp` enforces argument indices and constants; the
  `compiler/c-contract/src/parser.cpp` test corpus is exercised by `c_contract.cmake`'s
  syntax and malformed contract cases.
- End-to-end: `compiler/driver/tests/c_contract.cmake` runs the reviewed contract through
  `c-analyze`, `trust --trust-report`, MCP trust report and builds/runs the fixture app;
  `lsp.contracts` checks editor diagnostics for inferred/unreviewed and duplicate contracts.

## 2. Resolution, precedence and hashing

### CT5. Multiple contracts and conflict handling

Contracts with the same name from several `.mosc` files are resolved as a group. A reviewed
contract **MUST** win over inferred contracts with the same name; inferred functions are
ignored when a reviewed contract exists and each ignored function produces
`W-CONTRACT-PRECEDENCE` (the check still succeeds with the reviewed contract). Two reviewed
contracts with the same name **MUST** have identical metadata and function/constant sets, or
the conflict is `E-CONTRACT-CONFLICT`; conflicting constants, function clauses or metadata
are errors. Identical duplicate clauses are reported as `W-CONTRACT-DUPLICATE` (duplicate
warning, not a conflict) in the resolver. Without a reviewed contract, inferred contracts
are merged under the inferred label. Contract canonicalization sorts constants, functions
and clauses, then hashes the canonical text (SHA-256) together with provenance and metadata;
the hash identifies the contract in the build cache, trust report and analyzer findings.

A contract change (even a `version` metadata bump) **MUST** change the hash, invalidate cached
generated C/object entries that depended on it, and be reflected in the trust report. The
compiler **MUST NOT** silently use an inferred contract as if it were reviewed; an inferred
contract keeps `contracted-safe=no` and its findings keep evidence `inferred`.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` loads reviewed + conflicting inferred
  contracts, expects reviewed output and `W-CONTRACT-PRECEDENCE` on stderr without the
  inferred contract replacing it; it also checks repeated `c-contract check` output and hash
  are deterministic; version edit changes hash and causes new generated C/object cache
  entries while the built app still prints `1\n3\n`. `compiler/driver/tests/lsp_contracts.cmake`
  checks the reviewed contract produces no diagnostics while inferred produces
  `W-CONTRACT-UNREVIEWED`.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` has a reviewed-vs-reviewed conflict
  expecting `E-CONTRACT-CONFLICT`, and duplicate constants expecting `E-CONTRACT-DUPLICATE`;
  `compiler/c-contract/src/resolve.cpp` contains the precedence/conflict/duplicate paths;
  `compiler/driver/tests/c_contract.cmake` runs `c-contract check` failure cases with
  nonzero exit.
- End-to-end: `compiler/driver/tests/c_contract.cmake` checks reviewed and inferred contracts
  in `c-analyze --format=json`, human output, trust report and MCP `trust_report`; the cache
  test enforces contract hash participation in build caches.

### CT6. Signature validation against C declarations

When the analyzer loads contracts for a C translation unit, every contracted function
**MUST** exist in the parsed C translation unit with a matching argument count and a
compatible role/signature shape; the current check rejects a contract whose argument count
differs from the C declaration, whose role fact is incompatible with the C parameter type
(for example `out_nullable_handle` on a parameter that is not an output handle) and other
signature mismatches. Unknown C functions are contract errors, not silently ignored. The
contract's `source`/`version`/`target` metadata describes which implementation assumptions
the review was for, but it does not replace checking the function shape against the parsed
header.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` runs `c-analyze --contract` with the
  compatible fixture header and source; contract check succeeds and analyzer emits findings
  with contract provenance/hash.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` edits the contract signature to
  `out_nullable_handle` for a borrowed-exclusive close argument and requires `c-analyze` to
  fail naming the contract and "incompatible with"; `c_contract.cmake` also exercises
  inference of signatures from a header/module and syntax errors; malformed metadata/role
  facts are rejected by `c-contract check` (`driver.c_contract`).
- End-to-end: `compiler/driver/tests/c_contract.cmake` checks the built fixture app and
  `c_contracts/sqlite_like/src/main.mos` runs against the compiled C implementation; the
  LSP contract test checks diagnostics and the review code action in-editor.

## 3. Trust labels, analyzer evidence and claims

### CT7. Trust levels and what `contracted-safe` means

The trust levels are:

1. **Raw C**: accurate imported ABI, no ownership/lifetime guarantees. Callers need
   `unsafe` in a strict module. Nothing about it is `contracted-safe`.
2. **Analyzed C**: analyzer findings under modelled assumptions (for example CA100/CA101/
   CA102 with evidence `proved` or `potential`). Absence of findings is not a contract.
3. **Contracted C**: a `.mosc` contract exists. `provenance reviewed` makes the contract
   `contracted-safe=yes` in `c-contract check` and `--trust-report`; `provenance inferred`
   stays `contracted-safe=no`. A safe Mosaic wrapper is safe only conditional on the foreign
   implementation following the reviewed contract, and the trust report must list that
   dependency (contract name, provenance, hash, C module/header use site). An inferred
   contract never earns the reviewed label.
4. **Verified implementation**: stronger evidence from testing/verification, still scoped
   assumptions; the current tooling does not infer this level automatically.

The compiler and analyzer **MUST NOT** claim "memory-safe C" or "verified" without naming
the contract/evidence scope. `mosaic c-contract check` prints
`contract <name> [reviewed|inferred] contracted-safe=yes|no hash=...`, plus source/version/
target metadata. `mosaic check --trust-report` lists contracts, modules, unsafe counts and
raw operations by module; the JSON/MCP surface exposes `contracts`, `provenance`,
`contracted_safe`, `hash` and `uses` (module/header/site). The language server offers an
action to change `provenance inferred;` to `provenance reviewed;` (a review edit), and warns
on inferred contracts with `W-CONTRACT-UNREVIEWED`; it must not silently mark inferred
contracts as reviewed.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` checks reviewed `contracted-safe=yes`,
  inferred `contracted-safe=no`, trust report lines with reviewed contract + hash + `use
  module c.h...` + site, MCP JSON fields `contracts`, `name`, `provenance`,
  `contracted_safe`, `hash`, `uses`; `lsp.contracts` checks the review code action title and
  replacing `provenance reviewed;`; `compiler/driver/tests/trust_report.cmake` checks strict
  module unsafe counts and grouped operation names.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` checks conflicts and bad signatures
  fail rather than producing a trusted report; `compiler/driver/tests/permissive.cmake`
  checks permissive modules are labelled `[permissive]` and strict raw calls still fail
  `E-TYPE-UNSAFE`; `compiler/driver/tests/c_contract.cmake` checks inferred output does not
  contain `contracted-safe=yes` and does not contain `[reviewed]`.
- End-to-end: `compiler/driver/tests/c_contract.cmake` checks the actual SQLite-like
  fixture application output, cache keys tied to contract hash, trust report before/after a
  contract version edit, and MCP trust report; `lsp.contracts` runs a real LSP session with
  didOpen/didChange/diagnostics/code action.

### CT8. C analyzer findings and evidence classes

The standalone analyzer (`mosaic c-analyze`) consumes a C translation unit or a
`compile_commands.json` with its real flags, builds function summaries and call/alias data,
and emits findings in human, JSON and SARIF formats. The current rule set and evidence
semantics:

- **CA000**: Clang/parse diagnostic in the analyzed C translation unit (severity from Clang;
  location in the C file).
- **CA100**: allocated pointer is not released on some or all paths. Definite leak evidence
  is `proved`; conditional/join leak evidence is `potential` with warning severity.
- **CA101**: pointer is released more than once. Error severity; evidence is `proved` when
  definite.
- **CA102**: pointer is dereferenced after release (`*p`, `p[...]`, `p->field`, loops,
  self-assignment aliases). Definite use is `proved` error; conditional use is `potential`
  warning. A pointer that escaped before release, was freed only after use, or was
  reassigned before use is not reported as a use-after-free unless a modeled path proves it.
- **CA200**: a call to a contracted function with conditional close/release behavior has its
  result ignored. Evidence is `reviewed` when the contract is reviewed, `inferred` when
  inferred; severity is warning; findings carry contract name/hash and supporting locations
  for the contract and its `ensures` clauses.

Findings are grouped by function and include `file`, 1-based `line`/`column`, `function`,
`code`, `severity`, `evidence` (`proved`, `potential`, `unknown`, `reviewed`, `inferred`),
`message`, and supporting locations where applicable. JSON/SARIF output must use the same
codes and evidence; `c-analyze` supports JSON, SARIF and human output and the LSP publishes
Tier A local findings in the editor with a separate `mosaic-c` source. The analyzer must
report incompleteness as unknown/omitted rather than converting an unknown indirect call or
missing source into a proved finding; `CA000` parse diagnostics are separate from findings.
Formal guarantees are not claimed for arbitrary C; results are "no findings under these
modeled assumptions" only.

Tests:
- Positive: `compiler/driver/tests/c_analyze.cmake` (`driver.c_analyze`) checks clean
  `main`/alloc/free sample has zero findings, JSON function/callee/allocator/macro metadata
  and Tier A markers; its included `compiler/driver/tests/c_analyze_uaf.cmake` checks
  `CA102` for definite, potential, subscript, member, loop and self-assignment uses,
  and that use-before-release/reuse-after-release/escaped-before-release are not falsely
  reported; `compiler/driver/tests/c_contract.cmake` checks `CA200` for ignored close and no
  finding for checked close; `compiler/driver/tests/lsp_c_analyze.cmake` checks LSP
  `mosaic-c` source, `CA100`/`CA000`, related locations and code actions; SARIF/JSON
  checks live in the same scripts.
- Compile-fail: the negative analyzer cases are fixed inputs with expected findings (the
  `c_analyze.cmake`/`c_analyze_uaf.cmake` fixtures assert CA100/CA101/CA102 presence,
  severity and evidence, and assert absence for valid counterparts); parse failures produce
  `CA000`/nonzero CLI errors as tested in `c_analyze.cmake` (missing file, malformed C,
  missing compilation database). `c-contract check` negative syntax/duplicate/conflict cases
  are in `driver.c_contract`.
- End-to-end: `driver.c_analyze` (including `c_analyze_uaf.cmake`), `driver.c_contract`, `lsp.c_analyzer`,
  `lsp.contracts` and `driver.trust_report` cover CLI, LSP, JSON, SARIF, MCP and the built
  C-backed application.

### CT9. Contract inference and review workflow

`mosaic c-contract infer <header-or-module> [-o file] [--include-dir ...] [--define ...]
[--std ...] [--target ...] [--sysroot ...]` inspects the C header (or manifest `[c.*]` module)
and emits a deterministic `.mosc` proposal with `provenance inferred;`. Inference fills
argument roles from C types/shapes (for example pointer output handles as
`out_nullable_handle`, borrowed/exclusive handles, status results, constants from enums/
macros), but inferred clauses **MUST NOT** be treated as reviewed evidence. Review is a human
edit: set `provenance reviewed;`, add `reviewed_by`/`evidence`, fix any missing effects, and
commit the `.mosc`. The compiler **MUST NOT** auto-promote an inferred contract to reviewed;
the LSP's review action is an explicit editor action that changes the file, and the tool
must still parse/check the result. Inference output is deterministic for the same header
and options, and `c-contract infer` of a header path and its manifest module name produce
the same contract text.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` runs `c-contract infer
  include/sqlite_like.h`, checks `contract sqlite_like {`, `provenance inferred;`,
  `fn sqlite_like_open`, `out_nullable_handle(sqlite_like)`, `constant SQLITE_OK = 0;` and
  `constant SQLITE_BUSY = 5;`; repeats inference and compares byte-for-byte; compares header
  inference with module-alias inference; checks `c-contract check` of the inferred file
  prints `[inferred] contracted-safe=no`; `lsp.contracts` checks the code action changes
  `provenance inferred;` to `provenance reviewed;`.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` checks inferred do not show
  `[reviewed]` or `contracted-safe=yes`, malformed contract files fail `c-contract check`,
  and bad signature contracts fail `c-analyze --contract`; `lsp.contracts` checks duplicate
  constant diagnostics and recovery to reviewed with no diagnostics.
- End-to-end: `compiler/driver/tests/c_contract.cmake` runs `c-analyze --contract` on both
  reviewed and inferred contracts, checks inferred findings carry `[inferred]` and
  `reviewed` findings carry `[reviewed]`, and checks the review-only action does not
  auto-upgrade trust labels in `--trust-report`.

### CT10. Analyzer and contract limits

The current C analyzer and contract language do not prove arbitrary C memory safety,
termination, data races or all callback behavior. In particular the following are explicit
limits, not hidden guarantees:

- Contract effects are a closed set (`owns`, `releases`/`frees`, `closed`, `still_open`,
  `initializes`); a general-purpose protocol state machine with arbitrary named states,
  transitions or parameters is not in this version. Model a resource protocol with handle
  roles + status result + conditional effects, and enforce additional state in a linear
  Mosaic wrapper.
- The analyzer's ownership findings currently model simple allocation families
  (`malloc`/`calloc`/`realloc`/`free`) and direct/summary edges; unknown allocator families,
  escaped handles, indirect calls without summaries, inline assembly and missing source
  produce unknown/omitted results rather than a proof. `c-analyze --format=json` reports
  function tiers and macros so consumers can see what was analyzed.
- Contracts are reviewed assumptions about an external implementation. The compiler cannot
  verify SQLite's C source against `closed`/`still_open`; the traceability is `source`,
  `version`, `reviewed_by`, `evidence`, hash and supporting locations. A valid `.mosc` does
  not turn raw C into a memory-safe implementation.
- Contract `target "host"` metadata is not a cross-target selector; C import and build
  configuration still controls the actual target ABI. Cross-target headers/flags must be
  configured for the target and contracts validated against that translation unit.
- The LSP/review tooling reports `W-CONTRACT-UNREVIEWED` for inferred contracts and offers
  a review edit; it does not infer evidence or silently change provenance. `mosaic
  c-contract check` only validates syntax/semantics/signatures; it does not execute tests or
  check the implementation.

Tests:
- Positive: `compiler/driver/tests/c_contract.cmake` demonstrates the supported protocol
  (SQLite-like `open`/`close` conditional effects), inference metadata, trust reports, LSP
  review edit and snapshot; `compiler/driver/tests/c_analyze.cmake` checks the modeled simple
  allocation family, JSON/SARIF/human output and Tier A/B metadata;
  `compiler/driver/tests/c_analyze_uaf.cmake` checks definite vs potential evidence and
  non-findings for escaped/reused/use-before-free cases.
- Compile-fail: `compiler/driver/tests/c_contract.cmake` checks malformed contracts,
  duplicate constants, conflicting reviewed contracts, invalid signatures and unknown
  constants; `compiler/driver/tests/c_analyze.cmake` checks missing file, malformed C
  (`CA000`) and missing/broken compilation database errors; `compiler/driver/tests/
  c_analyze.cmake` checks invalid `--contract`/`--compdb` combinations.
- End-to-end: `compiler/driver/tests/c_contract.cmake` covers CLI + C analyzer + trust
  report + MCP + built app; `compiler/driver/tests/lsp_contracts.cmake` and
  `lsp_c_analyze.cmake` cover the editor path; `compiler/driver/tests/cross_targets.cmake`
  covers target-specific build/configuration behavior (not contract reinterpretation).

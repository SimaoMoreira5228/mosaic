# Mosaic

Mosaic is a small systems language and toolchain with explicit ownership, linear types, views, a typed MIR, an interpreter, and a C backend. The compiler embeds Clang and lld, so building a program doesn't depend on whatever C toolchain happens to be installed.

It's still early. The language, stdlib, editor tooling, and proof work are all moving at once, and some edges are sharper than others.

## Things in the tree

- `compiler/` has the compiler crates: lexer, parser, formatter, Sema, MIR, ownership checker, interpreter, C codegen, C imports, contracts, analysis, and the driver.
- `std/` has the core, allocator, and hosted standard library modules.
- `tools/` has the fuzzer, benchmark harness, grammar files, and toolchain scripts.
- `proofs/` has the Lean model for the ownership and safety arguments.
- `toolchain/` holds pinned toolchain and sysroot manifests.

## Building

You need CMake 3.25+, Ninja (or Make), a C++23 compiler, and a static LLVM/Clang/lld prefix. The pinned toolchain version is 22.1.8.

```sh
cmake -S . -B build -G Ninja \
  -DMOSAIC_WERROR=ON \
  -DMOSAIC_LLVM_PREFIX=/path/to/llvm-prefix \
  -DMOSAIC_DEFAULT_SYSROOT_ROOT=/path/to/sysroots
cmake --build build
```

Hosted cross-target tests also look for staged sysroots under `MOSAIC_DEFAULT_SYSROOT_ROOT`. Generated sysroots and caches stay out of git.

The `./dev` helper wraps the usual configure/build/test and sanitizer runs:

```sh
./dev build
./dev test
./dev sanitize
```

## Poking at it

```sh
mosaic check file.mos
mosaic run file.mos
mosaic build file.mos -o app
mosaic test
mosaic lsp
```

Run `mosaic` with no arguments for the full command list. There's also C import inspection, C analysis, contract checks, cross-target builds, and the MCP server in there.

## License

Apache-2.0. See `LICENSE`.

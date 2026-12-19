import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import urllib.request
from collections import defaultdict
from pathlib import Path


def manifest_path():
    return Path(__file__).resolve().parents[2] / "toolchain" / "glibc.json"


class Reader:
    def __init__(self, data):
        self.data = data
        self.offset = 0

    def u8(self):
        value = self.data[self.offset]
        self.offset += 1
        return value

    def u16(self):
        if self.offset + 2 > len(self.data):
            return 0
        value = struct.unpack_from("<H", self.data, self.offset)[0]
        self.offset += 2
        return value

    def _advance(self, count):
        ok = self.offset + count <= len(self.data)
        if ok:
            self.offset += count
        return ok

    def cstr(self):
        end = self.data.find(b"\0", self.offset)
        if end < 0:
            raise ValueError("unterminated abilist string")
        text = self.data[self.offset : end].decode()
        self.offset = end + 1
        return text

    def leb(self):
        result = 0
        shift = 0
        while True:
            byte = self.u8()
            result |= (byte & 0x7F) << shift
            if byte & 0x80 == 0:
                return result
            shift += 7


LIBS = [
    ("m", 6, None),
    ("c", 6, None),
    ("ld", 2, None),
    ("resolv", 2, None),
    ("pthread", 0, (2, 34, 0)),
    ("dl", 2, (2, 34, 0)),
    ("rt", 1, (2, 34, 0)),
    ("util", 1, (2, 34, 0)),
]


class Abilists:
    def __init__(self, data):
        reader = Reader(data)
        count = reader.u8()
        names = [reader.cstr() for _ in range(count)]
        if [name for name, _, _ in LIBS] != names:
            raise ValueError("unexpected abilist library order")
        self.versions = [
            (reader.u8(), reader.u8(), reader.u8()) for _ in range(reader.u8())
        ]
        self.targets = [reader.cstr() for _ in range(reader.u8())]
        self.inclusions = data[reader.offset :]

    def symbols(self, lib, target, max_version):
        reader = Reader(self.inclusions)
        result = {"function": [], "object": []}
        for is_object in (False, True):
            count = reader.u16()
            name = None
            picked = []
            for _ in range(count):
                if name is None:
                    picked = []
                    name = reader.cstr()
                targets = reader.leb()
                size = reader.leb() if is_object else 0
                lib_byte = reader.u8()
                terminal = bool(lib_byte & 0x80)
                eligible = (lib_byte & 0x7F) == lib and (targets & (1 << target)) != 0
                while True:
                    byte = reader.u8()
                    version_index = byte & 0x7F
                    if eligible and version_index <= max_version:
                        found = next((p for p in picked if p[0] == version_index), None)
                        if found is None:
                            picked.append([version_index, size])
                        else:
                            found[1] = size
                    if byte & 0x80:
                        break
                if not terminal:
                    continue
                name_out = name
                name = None
                if picked and name_out:
                    result["object" if is_object else "function"].append(
                        (name_out, picked)
                    )
        return result


def parse_version(text):
    parts = [int(x) for x in text.split(".")]
    return tuple(parts + [0] * (3 - len(parts)))[:3]


def version_less(a, b):
    return tuple(a) <= tuple(b)


def extract_member(archive, name):
    with tarfile.open(archive, "r:xz") as bundle:
        try:
            member = bundle.getmember(name)
        except KeyError:
            return None
        return bundle.extractfile(member).read()


def extract_headers(archive, arch, root):
    include = root / "usr" / "include"
    include.mkdir(parents=True, exist_ok=True)
    header_arch = {"i686": "x86", "riscv32": "riscv", "riscv64": "riscv"}.get(
        arch, arch
    )
    generic_prefixes = [
        "zig-0.17.1/lib/libc/include/generic-glibc/",
        "zig-0.17.1/lib/libc/include/any-linux-any/",
        f"zig-0.17.1/lib/libc/include/{header_arch}-linux-any/",
        f"zig-0.17.1/lib/libc/include/{header_arch}-linux-gnu/",
    ]
    with tarfile.open(archive, "r:xz") as bundle:
        members = [m for m in bundle.getmembers() if m.isfile()]
        for prefix in generic_prefixes:
            for member in members:
                if not member.name.startswith(prefix):
                    continue
                relative = member.name[len(prefix) :]
                if not relative.endswith((".h", "stubs.h")):
                    continue
                destination = include / relative
                destination.parent.mkdir(parents=True, exist_ok=True)
                data = bundle.extractfile(member)
                if data is not None:
                    destination.write_bytes(data.read())
        glibc_prefix = "zig-0.17.1/lib/libc/glibc/"
        for member in members:
            if not member.name.startswith(glibc_prefix):
                continue
            relative = member.name[len(glibc_prefix) :]
            if not relative.endswith(".h"):
                continue
            parts = relative.split("/")
            if parts[0] == "include":
                relative = "/".join(parts[1:])
            elif parts[0] == "sysdeps":
                if len(parts) < 3:
                    continue
                arch_aliases = {arch, "generic", "nptl"}
                if arch == "x86_64":
                    arch_aliases.add("x86")
                if arch == "riscv64":
                    arch_aliases.add("riscv")
                if parts[1] not in arch_aliases:
                    continue
                rest = parts[2:]
                while rest and rest[0] in arch_aliases:
                    rest = rest[1:]
                if not rest:
                    continue
                relative = "/".join(rest)
            elif parts[0] == "bits":
                pass
            else:
                relative = "/".join(parts[1:])
            destination = include / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            data = bundle.extractfile(member)
            if data is not None:
                destination.write_bytes(data.read())
    (root / "include").symlink_to("usr/include")


def assemble_and_link(target, asm, work, output, soname, versions):
    work.mkdir(parents=True, exist_ok=True)
    asm_path = work / (soname + ".s")
    obj_path = work / (soname + ".o")
    map_path = work / (soname + ".map")
    asm_path.write_text(asm)
    map_path.write_text("".join(f"{v} {{ }};\n" for v in versions))
    subprocess.run(
        ["clang", f"--target={target}", "-c", str(asm_path), "-o", str(obj_path)],
        check=True,
    )
    subprocess.run(
        [
            "clang",
            f"--target={target}",
            "-fuse-ld=lld",
            "-nostdlib",
            "-shared",
            "-Wl,--version-script," + str(map_path),
            "-Wl,-soname," + soname,
            "-o",
            str(output),
            str(obj_path),
        ],
        check=True,
    )


def stub_asm(abi, symbols, ptr64):
    lines = [".text\n"]
    word = ".quad" if ptr64 else ".long"
    version_names = set()
    for kind in ("function", "object"):
        for name, picked in symbols[kind]:
            latest = max(p[0] for p in picked)
            for index, size in sorted(picked):
                version = abi.versions[index]
                version_name = f"GLIBC_{version[0]}.{version[1]}" + (
                    f".{version[2]}" if version[2] else ""
                )
                version_names.add(version_name)
                label = f"{name}_v_{index}_{kind[0]}"
                marker = "@@" if index == latest else "@"
                asm_kind = "%object" if kind == "object" else "%function"
                lines.append(f".balign 8\n.globl {label}\n.type {label}, {asm_kind}\n")
                lines.append(f".symver {label}, {name}{marker}{version_name}, remove\n")
                if kind == "object":
                    lines.append(
                        f".size {label}, {max(size, 1)}\n{label}: .zero {max(size, 1)}\n"
                    )
                else:
                    lines.append(f"{label}: .quad 0\n")
    return "".join(lines), sorted(version_names)


def stub_gcc_s(target, work, output, ptr64):
    symbols = ["__gcc_personality_v0", "_Unwind_Resume", "_Unwind_Backtrace"]
    word = ".quad" if ptr64 else ".long"
    asm = [".text\n"]
    for name in symbols:
        asm.append(
            f".balign 8\n.globl {name}\n.type {name}, %function\n.symver {name}, {name}@@GCC_3.0, remove\n{name}: {word} 0\n"
        )
    assemble_and_link(target, "".join(asm), work, output, "libgcc_s.so.1", ["GCC_3.0"])


def generate_crt(target, arch, root, work, ptr64):
    libs = [root / "lib", root / "usr/lib", root / "usr/lib" / f"{arch}-linux-gnu"]
    for directory in libs:
        directory.mkdir(parents=True, exist_ok=True)
    if target.startswith("x86_64"):
        for name in ("crt1.o", "Scrt1.o", "crti.o", "crtn.o"):
            source = Path("/usr/lib64") / name
            if source.exists():
                for directory in libs:
                    (directory / name).write_bytes(source.read_bytes())
        gcc_dir = root / "usr/lib/gcc/x86_64-redhat-linux/16"
        gcc_dir.mkdir(parents=True, exist_ok=True)
        for name in (
            "crtbegin.o",
            "crtbeginS.o",
            "crtend.o",
            "crtendS.o",
            "libgcc.a",
            "libgcc_eh.a",
        ):
            found = list(Path("/usr/lib/gcc/x86_64-redhat-linux").glob(f"*/{name}"))
            if found:
                for directory in [gcc_dir, *libs]:
                    (directory / name).write_bytes(found[0].read_bytes())
        return

    startup = {
        "aarch64": """.text
.globl _start
.type _start, %function
_start:
    mov x29, #0
    mov x30, #0
    mov x5, x0
    ldr x1, [sp]
    add x2, sp, #8
    mov x6, sp
    adrp x0, main
    add x0, x0, :lo12:main
    mov x3, #0
    mov x4, #0
    bl __libc_start_main
    brk #0
.section .note.GNU-stack,"",%progbits
""",
        "riscv64": """.text
.globl _start
.type _start, %function
_start:
    mv a5, a0
    ld a1, 0(sp)
    addi a2, sp, 8
    mv a6, sp
    la a0, main
    li a3, 0
    li a4, 0
    call __libc_start_main
    unimp
""",
        "riscv32": """.text
.globl _start
.type _start, %function
_start:
    mv a5, a0
    lw a1, 0(sp)
    addi a2, sp, 8
    mv a6, sp
    la a0, main
    li a3, 0
    li a4, 0
    call __libc_start_main
    unimp
""",
        "arm": """.syntax unified
.text
.globl _start
.type _start, %function
_start:
    mov r11, #0
    mov r10, #0
    ldr r0, =main
    ldr r1, [sp]
    add r2, sp, #4
    mov r3, #0
    mov r4, #0
    mov r5, #0
    mov r6, sp
    bl __libc_start_main
    b .
.section .note.GNU-stack,"",%progbits
""",
        "i686": """.text
.globl _start
.type _start, %function
_start:
    xorl %ebp, %ebp
    movl %edx, %ecx
    popl %esi
    movl %esp, %edx
    andl $-16, %esp
    pushl %eax
    pushl %esp
    pushl %edx
    pushl %ecx
    pushl $0
    pushl $0
    pushl %esi
    pushl $main
    call __libc_start_main
    hlt
.section .note.GNU-stack,"",%progbits
""",
    }
    arch_name = target.split("-")[0]
    asm = startup.get(arch_name, "")
    if asm:
        work.mkdir(parents=True, exist_ok=True)
        src = work / "start.s"
        obj = work / "Scrt1.o"
        src.write_text(asm)
        subprocess.run(
            ["clang", f"--target={target}", "-c", str(src), "-o", str(obj)], check=True
        )
        for directory in libs:
            for name in ("Scrt1.o", "crt1.o"):
                (directory / name).write_bytes(obj.read_bytes())
        for name in ("crti.o", "crtn.o"):
            empty = work / name.replace(".o", ".s")
            empty.write_text('.section .note.GNU-stack,"",%progbits\n')
            out = work / name
            subprocess.run(
                ["clang", f"--target={target}", "-c", str(empty), "-o", str(out)],
                check=True,
            )
            for directory in libs:
                (directory / name).write_bytes(out.read_bytes())
        crtbegin = work / "crtbeginS.s"
        word = ".quad" if ptr64 else ".long"
        crtbegin.write_text(
            f".data\n.globl __dso_handle\n.hidden __dso_handle\n__dso_handle: {word} __dso_handle\n"
        )
        out = work / "crtbeginS.o"
        subprocess.run(
            ["clang", f"--target={target}", "-c", str(crtbegin), "-o", str(out)],
            check=True,
        )
        for directory in libs:
            (directory / "crtbeginS.o").write_bytes(out.read_bytes())
            (directory / "crtbegin.o").write_bytes(out.read_bytes())
        (work / "crtendS.s").write_text('.section .note.GNU-stack,"",%progbits\n')
        subprocess.run(
            [
                "clang",
                f"--target={target}",
                "-c",
                str(work / "crtendS.s"),
                "-o",
                str(work / "crtendS.o"),
            ],
            check=True,
        )
        for directory in libs:
            (directory / "crtendS.o").write_bytes((work / "crtendS.o").read_bytes())
            (directory / "crtend.o").write_bytes((work / "crtendS.o").read_bytes())


def main():
    if len(sys.argv) < 4:
        raise SystemExit(
            "usage: glibc_stubs.py <output> <arch-version> <triple> [abi-archive]"
        )
    root = Path(sys.argv[1])
    version = parse_version(sys.argv[2])
    triple = sys.argv[3]
    manifest = json.loads(manifest_path().read_text())
    archive = Path(sys.argv[4]) if len(sys.argv) > 4 else None
    if archive is None:
        work = root.parent / "glibc-stubs-cache"
        work.mkdir(parents=True, exist_ok=True)
        archive = work / "zig-source.tar.xz"
        if not archive.exists():
            urllib.request.urlretrieve(manifest["source"], archive)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    if digest != manifest["sha256"]:
        raise SystemExit("sha256 mismatch for glibc ABI source")
    abi_bytes = extract_member(archive, manifest["abilists"])
    if abi_bytes is None:
        raise SystemExit("glibc abilists missing from source archive")
    abi = Abilists(abi_bytes)
    arch = triple.split("-")[0]
    abilists_targets = {
        "x86_64": "x86_64-linux-gnu",
        "aarch64": "aarch64-linux-gnu",
        "arm": "arm-linux-gnueabihf",
        "riscv64": "riscv64-linux-gnu",
        "riscv32": "riscv32-linux-gnu",
        "i686": "x86-linux-gnu",
    }
    target_name = abilists_targets.get(arch, f"{arch}-linux-gnu")
    if target_name not in abi.targets:
        raise SystemExit(f"target {target_name} not in glibc abilists")
    target_index = abi.targets.index(target_name)
    version_index = next((i for i, v in enumerate(abi.versions) if v == version), None)
    if version_index is None:
        raise SystemExit(f"glibc version {sys.argv[2]} not in abilists")
    extract_headers(archive, arch, root)
    libdir = root / "usr/lib" / f"{arch}-linux-gnu"
    libdir.mkdir(parents=True, exist_ok=True)
    work = root.parent / f"glibc-work-{arch}"
    shutil.rmtree(work, ignore_errors=True)
    ptr64 = arch not in ("arm", "i686", "riscv32")
    all_versions = sorted(
        {
            f"GLIBC_{v[0]}.{v[1]}" + (f".{v[2]}" if v[2] else "")
            for v in abi.versions[: version_index + 1]
        }
    )
    for index, (name, soname_major, removed) in enumerate(LIBS):
        if removed is not None and version >= removed:
            continue
        symbols = abi.symbols(index, target_index, version_index)
        asm, versions = stub_asm(abi, symbols, ptr64)
        versions = all_versions
        if name == "ld":
            soname = {
                "aarch64": "ld-linux-aarch64.so.1",
                "x86_64": "ld-linux-x86-64.so.2",
                "riscv64": "ld-linux-riscv64-lp64d.so.1",
                "arm": "ld-linux-armhf.so.3",
                "i686": "ld-linux.so.2",
            }.get(arch, f"ld-linux-{arch}.so.2")
        else:
            soname = f"lib{name}.so.{soname_major}"
        out = libdir / soname
        assemble_and_link(triple, asm, work, out, soname, versions)
        for directory in (root / "lib", root / "usr/lib"):
            directory.mkdir(parents=True, exist_ok=True)
            link = directory / soname
            if link.exists() or link.is_symlink():
                link.unlink()
            link.symlink_to(out)
            if name != "ld":
                link_so = directory / f"lib{name}.so"
                if link_so.exists() or link_so.is_symlink():
                    link_so.unlink()
                link_so.symlink_to(out)
    stub_gcc_s(triple, work, libdir / "libgcc_s.so.1", ptr64)
    for directory in (root / "lib", root / "usr/lib"):
        for nm in ("libgcc_s.so.1", "libgcc_s.so"):
            link = directory / nm
            if link.exists() or link.is_symlink():
                link.unlink()
            link.symlink_to(libdir / "libgcc_s.so.1")
    generate_crt(triple, arch, root, work, ptr64)
    shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()

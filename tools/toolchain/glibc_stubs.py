import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path
from collections import defaultdict


def parse_elf(path):
    data = Path(path).read_bytes()
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise ValueError("ELF64 LE expected")
    eh = struct.unpack_from("<16sHHIQQQIHHHHHH", data, 0)
    e_shoff, e_shentsize, e_shnum, e_shstrndx = eh[6], eh[11], eh[12], eh[13]
    secs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh = struct.unpack_from("<IIQQQQIIQQ", data, off)
        secs.append(sh)
    shstr = data[secs[e_shstrndx][4] : secs[e_shstrndx][4] + secs[e_shstrndx][5]]
    byname = {}
    for sh in secs:
        noff = sh[0]
        end = shstr.find(b"\0", noff)
        name = shstr[noff:end].decode()
        byname[name] = sh
    dynsym = byname[".dynsym"]
    dynstr = byname[".dynstr"]
    versym = byname[".gnu.version"]
    verdef = byname.get(".gnu.version_d")
    strings = data[dynstr[4] : dynstr[4] + dynstr[5]]

    def cstr(off):
        end = strings.find(b"\0", off)
        return strings[off:end].decode("utf-8", "replace")

    ver_names = {0: "", 1: "*"}
    if verdef:
        off = verdef[4]
        end = off + verdef[5]
        while off < end:
            vd_version, vd_flags, vd_ndx, vd_cnt, vd_hash, vd_aux, vd_next = (
                struct.unpack_from("<HHHHIII", data, off)
            )
            aux = off + vd_aux
            vda_name, vda_next = struct.unpack_from("<II", data, aux)
            ver_names[vd_ndx & 0x7FFF] = cstr(vda_name)
            if vd_next == 0:
                break
            off += vd_next
    vs = data[versym[4] : versym[4] + versym[5]]
    syms = []
    count = dynsym[5] // 24
    for i in range(count):
        st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from(
            "<IBBHQQ", data, dynsym[4] + i * 24
        )
        if st_shndx == 0:
            continue
        bind = st_info >> 4
        if bind not in (1, 2):
            continue
        name = cstr(st_name)
        if not name:
            continue
        vraw = struct.unpack_from("<H", vs, i * 2)[0] if (i * 2 + 2) <= len(vs) else 0
        vidx = vraw & 0x7FFF
        vname = ver_names.get(vidx, "")
        kind = "object" if (st_info & 0xF) == 1 else "function"
        syms.append((name, vname, kind, st_size))
    return syms


def ver_tuple(name, target):
    m = re.match(r"GLIBC_(\d+)\.(\d+)(?:\.(\d+))?", name)
    if not m:
        return None
    v = (int(m.group(1)), int(m.group(2)), int(m.group(3) or 0))
    if v <= target:
        return v
    return None


def build_stub(out, soname, src_path, target):
    syms = parse_elf(src_path)
    grouped = defaultdict(list)
    for name, vname, kind, size in syms:
        if not vname or vname in ("GLIBC_PRIVATE",):
            continue
        if vname.startswith("GLIBC_"):
            vt = ver_tuple(vname, target)
            if vt is None:
                continue
        elif vname.startswith("GCC_"):
            vt = (0, int(re.search(r"(\d+)", vname).group(1)), 0)
        else:
            continue
        key = name
        grouped[key].append((vt, vname, kind, size))
    asm = [".text\n"]
    for name, entries in sorted(grouped.items()):
        seen = {}
        for vt, vname, kind, size in entries:
            seen[vname] = (vt, kind, size)
        items = sorted(seen.items(), key=lambda kv: kv[1][0])
        defname = items[-1][0]
        for vname, (vt, kind, size) in items:
            label = name + "_v_" + re.sub(r"\W", "_", vname)
            marker = "@@" if vname == defname else "@"
            typ = "%object" if kind == "object" else "%function"
            asm.append(f".balign 8\n.text\n.globl {label}\n.type {label}, {typ}\n")
            asm.append(f".symver {label}, {name}{marker}{vname}, remove\n")
            if kind == "object":
                sz = max(size, 1)
                asm.append(f".size {label}, {sz}\n{label}: .zero {sz}\n")
            else:
                asm.append(f"{label}: .quad 0\n")
    versions = sorted({v for n in grouped.values() for _, v, _, _ in n})
    map_text = "".join(f"{v} {{ }};\n" for v in versions)
    work = out.parent / "work"
    work.mkdir(parents=True, exist_ok=True)
    asm_path = work / (soname + ".s")
    obj_path = work / (soname + ".o")
    map_path = work / (soname + ".map")
    asm_path.write_text("".join(asm))
    map_path.write_text(map_text)
    subprocess.run(["clang", "-c", str(asm_path), "-o", str(obj_path)], check=True)
    dest = out / soname
    subprocess.run(
        [
            "ld.lld",
            "-shared",
            "-z",
            "noexecstack",
            "--version-script",
            str(map_path),
            "-soname",
            soname,
            "-o",
            str(dest),
            str(obj_path),
        ],
        check=True,
    )
    return len(grouped)


def main():
    root = Path(sys.argv[1])
    target = tuple(int(x) for x in sys.argv[2].split(".")) + (0,) * (
        3 - len(sys.argv[2].split("."))
    )
    target = target[:3]
    lib = root / "lib"
    usrlib = root / "usr/lib/x86_64-linux-gnu"
    usrlib2 = root / "usr/lib"
    for d in (
        lib,
        usrlib,
        usrlib2,
        root / "usr/lib/gcc/x86_64-redhat-linux/16",
        root / "lib64",
    ):
        d.mkdir(parents=True, exist_ok=True)
    for inc in (root / "include", root / "usr/include"):
        if inc.exists() or inc.is_symlink():
            inc.unlink()
        inc.symlink_to("/usr/include")
    for name in ["Scrt1.o", "crt1.o", "crti.o", "crtn.o"]:
        src = Path("/usr/lib64") / name
        if src.exists():
            for d in (lib, usrlib, usrlib2):
                (d / name).write_bytes(src.read_bytes())
    for name in [
        "crtbegin.o",
        "crtbeginS.o",
        "crtend.o",
        "crtendS.o",
        "libgcc.a",
        "libgcc_eh.a",
    ]:
        found = list(Path("/usr/lib/gcc/x86_64-redhat-linux").glob(f"*/{name}"))
        if found:
            for d in (root / "usr/lib/gcc/x86_64-redhat-linux/16", usrlib, lib):
                (d / name).write_bytes(found[0].read_bytes())
    build_stub(usrlib, "libgcc_s.so.1", "/usr/lib64/libgcc_s.so.1", target)
    for d in (root / "usr/lib/gcc/x86_64-redhat-linux/16", lib, root / "lib64"):
        src = usrlib / "libgcc_s.so.1"
        for nm in ("libgcc_s.so.1", "libgcc_s.so"):
            dst = d / nm
            if dst.exists() or dst.is_symlink():
                dst.unlink()
            dst.symlink_to(src)
    libs = {
        "libc.so.6": "/usr/lib64/libc.so.6",
        "libm.so.6": "/usr/lib64/libm.so.6",
        "libpthread.so.0": "/usr/lib64/libpthread.so.0",
        "libdl.so.2": "/usr/lib64/libdl.so.2",
        "librt.so.1": "/usr/lib64/librt.so.1",
    }
    for soname, src in libs.items():
        build_stub(usrlib, soname, src, target)
        for d in (lib, usrlib2):
            if (d / soname).exists() or (d / soname).is_symlink():
                (d / soname).unlink()
            (d / soname).symlink_to(usrlib / soname)
        linkname = soname.split(".")[0] + ".so"
        for d in (usrlib, lib, usrlib2):
            if (d / linkname).exists() or (d / linkname).is_symlink():
                (d / linkname).unlink()
            (d / linkname).symlink_to(
                "lib" + soname[3:] if d == usrlib else str(usrlib / soname)
            )
    try:
        (root / "lib64/ld-linux-x86-64.so.2").symlink_to(
            "/usr/lib64/ld-linux-x86-64.so.2"
        )
    except FileExistsError:
        pass
    shutil.rmtree(root.parent / "work", ignore_errors=True)


main()

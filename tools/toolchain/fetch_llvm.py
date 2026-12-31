import hashlib
import json
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import urllib.request
from pathlib import Path


def verify(path: Path, expected: str) -> None:
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if digest != expected:
        raise SystemExit(f"sha256 mismatch for {path}: {digest} != {expected}")


def patch_windows_headers(destination: Path) -> None:
    diagnostic = destination / "include" / "clang" / "Basic" / "Diagnostic.h"
    text = diagnostic.read_text()
    inline = "std::unique_ptr<DiagnosticConsumer> takeClient() { return std::move(Owner); }"
    if inline in text:
        text = text.replace(inline, "std::unique_ptr<DiagnosticConsumer> takeClient();")
        marker = "} // namespace clang"
        before, separator, after = text.rpartition(marker)
        if not separator:
            raise SystemExit("cannot patch Diagnostic.h: namespace marker missing")
        definition = (
            "inline std::unique_ptr<DiagnosticConsumer> DiagnosticsEngine::takeClient() {\n"
            "  return std::move(Owner);\n"
            "}\n\n"
        )
        diagnostic.write_text(before + definition + separator + after)


def default_host() -> str:
    machine = platform.machine().lower()
    arch = "aarch64" if machine in ("arm64", "aarch64") else "x86_64"
    if sys.platform.startswith("win"):
        return f"{arch}-pc-windows-msvc"
    if sys.platform == "darwin":
        return f"{arch}-apple-darwin"
    return f"{arch}-unknown-linux-gnu"


def main() -> None:
    if len(sys.argv) < 2:
        raise SystemExit("usage: fetch_llvm.py <prefix-dir> [archive] [manifest]")
    destination = Path(sys.argv[1])
    manifest_path = (
        Path(sys.argv[3])
        if len(sys.argv) > 3
        else Path(__file__).resolve().parents[2] / "toolchain" / "llvm.json"
    )
    manifest = json.loads(manifest_path.read_text())
    host = os.environ.get("MOSAIC_LLVM_HOST") or manifest.get("host") or default_host()
    artifact = manifest["host_artifacts"][host]
    archive = Path(sys.argv[2]) if len(sys.argv) > 2 else None
    if archive is None:
        environment = os.environ.get("MOSAIC_LLVM_ARCHIVE")
        if environment:
            archive = Path(environment)
        else:
            archive = destination.parent / artifact["archive"]
    if not archive.is_file() and artifact.get("url"):
        archive.parent.mkdir(parents=True, exist_ok=True)
        partial = archive.with_name(archive.name + ".part")
        with urllib.request.urlopen(artifact["url"], timeout=120) as response:
            with partial.open("wb") as output:
                shutil.copyfileobj(response, output, length=1024 * 1024)
        partial.replace(archive)
    if not archive.is_file():
        raise SystemExit(
            f"LLVM archive not found at {archive}; set MOSAIC_LLVM_ARCHIVE or pass archive path"
        )
    verify(archive, artifact["sha256"])

    if destination.exists():
        shutil.rmtree(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    staging = destination.parent / (destination.name + ".extract")
    if staging.exists():
        shutil.rmtree(staging)
    staging.mkdir(parents=True)
    suffix = "".join(archive.suffixes)
    if suffix.endswith(".zst"):
        command = ["tar", "--zstd", "-xf", str(archive), "-C", str(staging)]
        subprocess.run(command, check=True)
    else:
        with tarfile.open(archive, "r:*") as bundle:
            if sys.version_info >= (3, 12):
                bundle.extractall(staging, filter="data")
            else:
                bundle.extractall(staging)
    entries = [entry for entry in staging.iterdir()]
    root = entries[0] if len(entries) == 1 and entries[0].is_dir() else staging
    if not (root / "lib/cmake/llvm/LLVMConfig.cmake").is_file():
        raise SystemExit(f"LLVM archive has no lib/cmake/llvm/LLVMConfig.cmake under {root}")
    resource = root / "lib" / "clang" / str(manifest["version"]).split(".")[0]
    if not (resource / "include" / "stddef.h").is_file():
        raise SystemExit(f"LLVM archive has no Clang resource headers under {resource}")
    if root != staging:
        shutil.move(str(root), str(destination))
        shutil.rmtree(staging, ignore_errors=True)
    else:
        shutil.move(str(staging), str(destination))
    if host == "x86_64-pc-windows-msvc":
        patch_windows_headers(destination)
    print(destination)


if __name__ == "__main__":
    main()

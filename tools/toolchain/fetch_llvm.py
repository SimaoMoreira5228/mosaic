import hashlib
import json
import os
import shutil
import subprocess
import sys
import urllib.request
from pathlib import Path


def verify(path: Path, expected: str) -> None:
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if digest != expected:
        raise SystemExit(f"sha256 mismatch for {path}: {digest} != {expected}")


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
    host = manifest.get("host", "x86_64-unknown-linux-gnu")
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
    else:
        command = ["tar", "-xf", str(archive), "-C", str(staging)]
    subprocess.run(command, check=True)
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
    print(destination)


if __name__ == "__main__":
    main()

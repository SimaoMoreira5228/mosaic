import hashlib
import json
import sys
import tarfile
import urllib.request
from pathlib import Path


def manifest_path() -> Path:
    return Path(__file__).resolve().parents[2] / "toolchain" / "darwin.json"


def verify(path: Path, expected: str) -> None:
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if digest != expected:
        raise SystemExit(f"sha256 mismatch for {path}: {digest} != {expected}")


def main() -> None:
    if len(sys.argv) < 2:
        raise SystemExit("usage: darwin_stubs.py <output-dir> [archive]")
    output = Path(sys.argv[1])
    archive = Path(sys.argv[2]) if len(sys.argv) > 2 else None
    manifest = json.loads(manifest_path().read_text())
    expected = manifest["sha256"]

    if archive is None:
        work = output.parent / "darwin-stubs-cache"
        work.mkdir(parents=True, exist_ok=True)
        archive = work / f"{manifest['sdk']}-{manifest['release']}.tar.xz"
        if not archive.exists():
            urllib.request.urlretrieve(manifest["url"], archive)
    verify(archive, expected)

    output.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive, "r:xz") as bundle:
        members = []
        for member in bundle.getmembers():
            parts = Path(member.name).parts
            if not parts or parts[0] != f"{manifest['sdk']}.sdk":
                continue
            if any(part == ".." for part in parts):
                continue
            member.name = str(Path(*parts[1:])) if len(parts) > 1 else "."
            if member.name == ".":
                continue
            members.append(member)
        bundle.extractall(output, members=members, filter="data")
    print(output)


if __name__ == "__main__":
    main()

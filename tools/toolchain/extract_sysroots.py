import shutil
import sys
import tarfile
from pathlib import Path

import zstandard


def safe_path(root: Path, name: str) -> Path:
    path = (root / name).resolve()
    if root != path and root not in path.parents:
        raise SystemExit(f"archive entry escapes destination: {name}")
    return path


def resolve_link(root: Path, link_path: Path, target: str) -> Path | None:
    if target.startswith("/mnt/hdd/tmp/mosaic-sysroots/"):
        return root / "mosaic-sysroots" / target.removeprefix("/mnt/hdd/tmp/mosaic-sysroots/")
    if target.startswith("/"):
        return None
    return (link_path.parent / target).resolve()


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_sysroots.py <archive.tar.zst> <destination>")
    archive = Path(sys.argv[1])
    destination = Path(sys.argv[2]).resolve()
    destination.mkdir(parents=True, exist_ok=True)
    pending_links: list[tuple[Path, str]] = []
    with archive.open("rb") as stream:
        reader = zstandard.ZstdDecompressor().stream_reader(stream)
        with tarfile.open(fileobj=reader, mode="r|") as bundle:
            for member in bundle:
                target = safe_path(destination, member.name)
                if member.issym():
                    pending_links.append((target, member.linkname))
                    continue
                if member.islnk():
                    pending_links.append((target, str(safe_path(destination, member.linkname))))
                    continue
                if member.isdir():
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                if not member.isfile():
                    continue
                target.parent.mkdir(parents=True, exist_ok=True)
                extracted = bundle.extractfile(member)
                if extracted is None:
                    continue
                with extracted, target.open("wb") as output:
                    shutil.copyfileobj(extracted, output)
    for link_path, target in pending_links:
        source = Path(target) if target.startswith(str(destination)) else resolve_link(
            destination, link_path, target
        )
        if source is None or not source.is_file():
            continue
        link_path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, link_path)


if __name__ == "__main__":
    main()

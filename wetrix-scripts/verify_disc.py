#!/usr/bin/env python3
"""Check that you have the real Aqua Aqua (USA, SLUS-20162) disc, and unpack it.

    wetrix-scripts/verify_disc.py <disc folder | image.iso | image.cue | image.bin>
    wetrix-scripts/verify_disc.py <image> --extract <folder>      # unpack a verified copy (e.g. disc/)

Every file on the disc is checked against config/aquaaqua-disc.json: its path, size and SHA-256. That file
holds hashes only, never game data. The port's code is recompiled from SLUS_201.62 and reads the other files
by name and offset, so it only works with an unmodified copy of that disc; anything else is refused.

Images: a 2048-byte-sector .iso, a raw CD .bin (MODE1/2352 or MODE2/2352, the usual dump format) or the
.cue beside it. Nothing beyond the Python standard library is needed. Dump your own disc: the project
cannot help with finding game files.

Maintainers only: --write-manifest <disc folder> rewrites config/aquaaqua-disc.json and
src/product/wetrix_disc_manifest.inc from a known-good folder.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "config/aquaaqua-disc.json"
HEADER = ROOT / "src/product/wetrix_disc_manifest.inc"
SECTOR = 2048


def load_manifest() -> dict:
    return json.loads(MANIFEST.read_text())


# ----------------------------------------------------------------------------------------------- images
class Image:
    """2048-byte user-data sectors of an .iso, or of a raw 2352-byte-sector .bin."""

    def __init__(self, path: Path):
        self.f = path.open("rb")
        size = path.stat().st_size
        head = self.f.read(16)
        if head[:12] == b"\x00\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\x00" and size % 2352 == 0:
            self.raw, self.count = True, size // 2352
            self.offset = 24 if head[15] == 2 else 16          # MODE2 Form 1 has an 8-byte subheader
        elif size % SECTOR == 0:
            self.raw, self.count, self.offset = False, size // SECTOR, 0
        else:
            raise SystemExit(f"{path}: not a 2048-byte .iso or a raw 2352-byte .bin")

    def read(self, lba: int, size: int) -> bytes:
        out = bytearray()
        sectors = (size + SECTOR - 1) // SECTOR
        if lba + sectors > self.count:
            raise SystemExit("the image is shorter than its directory says: a damaged or incomplete dump")
        for i in range(sectors):
            if self.raw:
                self.f.seek((lba + i) * 2352 + self.offset)
            else:
                self.f.seek((lba + i) * SECTOR)
            out += self.f.read(SECTOR)
        return bytes(out[:size])

    def chunks(self, lba: int, size: int, step: int = 256):
        """The file's bytes in pieces of `step` sectors."""
        done = 0
        while done < size:
            n = min(step * SECTOR, size - done)
            yield self.read(lba + done // SECTOR, n)
            done += n


def walk_iso(img: Image) -> dict[str, tuple[int, int]]:
    """{'AUDIO/BGM.IRX': (lba, size), ...} for every file, from the primary volume descriptor at sector 16."""
    pvd = img.read(16, SECTOR)
    if pvd[1:6] != b"CD001" or pvd[0] != 1:
        raise SystemExit("no ISO 9660 volume in this image: is it a PS2 disc dump?")
    files: dict[str, tuple[int, int]] = {}

    def directory(lba: int, size: int, prefix: str, depth: int) -> None:
        if depth > 8:
            return
        data = img.read(lba, size)
        pos = 0
        while pos < len(data):
            length = data[pos]
            if length == 0:                                   # records never cross a sector: skip to the next
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            rec = data[pos:pos + length]
            ext_lba, ext_size = struct.unpack_from("<I", rec, 2)[0], struct.unpack_from("<I", rec, 10)[0]
            flags, name_len = rec[25], rec[32]
            name = rec[33:33 + name_len]
            pos += length
            if name in (b"\x00", b"\x01"):
                continue
            name = re.sub(r";\d+$", "", name.decode("ascii", "replace")).rstrip(".")
            if flags & 2:
                directory(ext_lba, ext_size, f"{prefix}{name}/", depth + 1)
            else:
                files[f"{prefix}{name}"] = (ext_lba, ext_size)

    root = pvd[156:156 + 34]
    directory(struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0], "", 0)
    return files


def image_path(arg: Path) -> Path:
    """The data file of a .cue (its first FILE line), or the image itself."""
    if arg.suffix.lower() != ".cue":
        return arg
    for line in arg.read_text(errors="replace").splitlines():
        m = re.match(r'\s*FILE\s+"?(.+?)"?\s+BINARY', line, re.I)
        if m:
            return arg.parent / m.group(1)
    raise SystemExit(f"{arg}: no FILE line")


# ----------------------------------------------------------------------------------------------- checks
def check(found: dict[str, int], hashes: dict[str, str], manifest: dict) -> list[str]:
    """Problems with the disc, as sentences (empty when it is the right disc)."""
    want = {f["path"]: f for f in manifest["files"]}
    problems = []
    lower = {p.lower(): p for p in found}
    for path, f in want.items():
        got = lower.get(path.lower())
        if got is None:
            problems.append(f"missing: {path}")
        elif found[got] != f["size"]:
            problems.append(f"wrong size: {path} ({found[got]} bytes, expected {f['size']})")
        elif hashes.get(got) not in (None, f["sha256"]):
            problems.append(f"different contents: {path} (SHA-256 {hashes[got][:16]}..., expected {f['sha256'][:16]}...)")
    return problems


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def verify_folder(folder: Path, manifest: dict) -> list[str]:
    files = {str(p.relative_to(folder)).replace(os.sep, "/"): p for p in folder.rglob("*") if p.is_file()}
    want = {f["path"].lower() for f in manifest["files"]}
    sizes = {k: p.stat().st_size for k, p in files.items()}
    first = check(sizes, {}, manifest)                         # cheap checks first: names and sizes
    if first:
        return first
    hashes = {k: sha256_file(p) for k, p in files.items() if k.lower() in want}
    return check(sizes, hashes, manifest)


def verify_image(path: Path, manifest: dict, extract: Path | None) -> list[str]:
    img = Image(image_path(path))
    entries = walk_iso(img)
    sizes = {k: v[1] for k, v in entries.items()}
    first = check(sizes, {}, manifest)
    if first:
        return first
    want = {f["path"].lower(): f for f in manifest["files"]}
    hashes = {}
    for name, (lba, size) in sorted(entries.items()):
        if name.lower() not in want:
            continue
        h = hashlib.sha256()
        out = None
        if extract:
            dest = extract / want[name.lower()]["path"]
            dest.parent.mkdir(parents=True, exist_ok=True)
            out = (dest.with_name(dest.name + ".part")).open("wb")
        for block in img.chunks(lba, size):
            h.update(block)
            if out:
                out.write(block)
        hashes[name] = h.hexdigest()
        if out:
            out.close()
            part = dest.with_name(dest.name + ".part")
            if hashes[name] == want[name.lower()]["sha256"]:
                part.replace(dest)
            else:
                part.unlink()
    return check(sizes, hashes, manifest)


# ----------------------------------------------------------------------------------------------- manifest
def write_manifest(folder: Path) -> None:
    files = sorted((str(p.relative_to(folder)).replace(os.sep, "/"), p) for p in folder.rglob("*") if p.is_file())
    entries = [{"path": rel, "size": p.stat().st_size, "sha256": sha256_file(p)} for rel, p in files]
    elf = next(e for e in entries if e["path"] == "SLUS_201.62")
    data = {
        "game": "Aqua Aqua (USA)",
        "serial": "SLUS-20162",
        "boot": "cdrom0:\\SLUS_201.62;1",
        "elf": elf,
        "note": "Hashes of the files on an unmodified disc. No game data: used to check your own copy.",
        "files": entries,
    }
    MANIFEST.write_text(json.dumps(data, indent=1) + "\n")
    rows = "\n".join(f'    {{"{e["path"]}", {e["size"]}ull, "{e["sha256"]}"}},' for e in entries)
    HEADER.write_text(
        "// Generated by wetrix-scripts/verify_disc.py --write-manifest from config/aquaaqua-disc.json: the path,\n"
        "// size and SHA-256 of every file on the Aqua Aqua (USA, SLUS-20162) disc. Hashes only, no game data.\n"
        f"{rows}\n")
    print(f"wrote {MANIFEST.relative_to(ROOT)} and {HEADER.relative_to(ROOT)}: {len(entries)} files")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("disc", type=Path, help="disc folder, .iso, .cue or .bin")
    ap.add_argument("--extract", type=Path, help="unpack a verified image into this folder")
    ap.add_argument("--write-manifest", action="store_true", help="maintainers: record this folder as the reference")
    args = ap.parse_args()
    if args.write_manifest:
        write_manifest(args.disc)
        return 0
    manifest = load_manifest()
    if args.disc.is_dir():
        if args.extract:
            raise SystemExit("--extract takes an image (.iso, .cue or .bin), not a folder")
        problems = verify_folder(args.disc, manifest)
    else:
        problems = verify_image(args.disc, manifest, args.extract)
    if problems:
        print(f"This is not an unmodified Aqua Aqua (USA, {manifest['serial']}) disc:", file=sys.stderr)
        for p in problems[:20]:
            print(f"  {p}", file=sys.stderr)
        if len(problems) > 20:
            print(f"  ... and {len(problems) - 20} more", file=sys.stderr)
        return 1
    print(f"OK: Aqua Aqua (USA, {manifest['serial']}), all {len(manifest['files'])} files match"
          + (f"; unpacked to {args.extract}" if args.extract else ""))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

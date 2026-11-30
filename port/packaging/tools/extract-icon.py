#!/usr/bin/env python3
"""Extract the 256x256 PNG app icon from the TortoiseGit .ico resource.

The Phase 1 packaging ships the real TortoiseGit application icon (GPL-2.0,
same project -- src/Resources/Tortoise.ico, so no licensing questions arise;
see TASK.md deliverable 4).  Modern .ico files store large sizes as embedded
PNGs, so extracting the 256x256 image is a pure byte-slice: no image library
or network access needed.

The extracted PNG is committed at
    port/packaging/icons/hicolor/256x256/apps/tortoisegit.png
This script documents how it was produced and regenerates it byte-identically:

    python3 port/packaging/tools/extract-icon.py

Supports: python3 >= 3.9, stdlib only.
"""

import struct
import sys
from pathlib import Path

PNG_MAGIC = b"\x89PNG\r\n\x1a\n"

REPO_ROOT = Path(__file__).resolve().parents[3]
SRC_ICO = REPO_ROOT / "src" / "Resources" / "Tortoise.ico"
OUT_PNG = (REPO_ROOT / "port" / "packaging" / "icons" / "hicolor" /
           "256x256" / "apps" / "tortoisegit.png")
WANTED_SIZE = 256


def die(msg: str) -> "NoReturn":  # type: ignore[valid-type]
    print("extract-icon.py: " + msg, file=sys.stderr)
    raise SystemExit(1)


def png_size(data: bytes) -> "tuple[int, int]":
    """Return (width, height) from the PNG IHDR chunk."""
    if len(data) < 24 or data[:8] != PNG_MAGIC:
        die("not a PNG image")
    width, height = struct.unpack(">II", data[16:24])
    return width, height


def main() -> None:
    if not SRC_ICO.is_file():
        die("icon source not found: %s" % SRC_ICO)
    data = SRC_ICO.read_bytes()
    if len(data) < 6:
        die("ico file too small: %s" % SRC_ICO)
    _reserved, ico_type, count = struct.unpack("<HHH", data[:6])
    if ico_type != 1:
        die("not an icon file (type %d)" % ico_type)
    if count == 0:
        die("ico contains no images")

    best = None  # (width, height, offset, size)
    for i in range(count):
        entry = data[6 + i * 16: 6 + (i + 1) * 16]
        if len(entry) != 16:
            die("truncated directory entry %d" % i)
        (width_b, height_b, _colors, _reserved, _planes, _bpp,
         size, offset) = struct.unpack("<BBBBHHII", entry)
        width = 256 if width_b == 0 else width_b
        height = 256 if height_b == 0 else height_b
        if best is None or width > best[0]:
            best = (width, height, offset, size)
    if best is None:
        die("no usable image entry")

    width, height, offset, size = best
    blob = data[offset:offset + size]
    if blob[:8] != PNG_MAGIC:
        die("largest entry (%dx%d) is not PNG-embedded; cannot extract "
            "without an image toolkit" % (width, height))

    out_width, out_height = png_size(blob)
    OUT_PNG.parent.mkdir(parents=True, exist_ok=True)
    OUT_PNG.write_bytes(blob)
    print("extracted %dx%d PNG (%d bytes) from %s"
          % (out_width, out_height, len(blob), SRC_ICO))
    print("written: %s" % OUT_PNG)
    if out_width < WANTED_SIZE or out_height < WANTED_SIZE:
        die("extracted image smaller than %d px" % WANTED_SIZE)


if __name__ == "__main__":
    main()

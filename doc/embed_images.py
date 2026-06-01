#!/usr/bin/env python3
"""Embed images into the LogView manual.

Reads the lean, image-free manual (LogView-Manual-No-Images.html), finds every
<img ... alt="NAME" ...> tag, looks for doc/images/NAME.png, and rewrites the
tag's src="" to a base64 data: URI so the picture travels inside the HTML.
Writes the result to LogView-Manual.html — a single, self-contained file for
distribution. The lean source stays untouched for editing.

Run from anywhere:  python embed_images.py
"""

import base64
import mimetypes
import re
import sys
from pathlib import Path

DOC = Path(__file__).resolve().parent
SRC = DOC / "LogView-Manual-No-Images.html"
OUT = DOC / "LogView-Manual.html"
IMAGES = DOC / "images"

# Match a whole <img ...> tag (so we can find its alt and rewrite its src,
# regardless of attribute order).
IMG_TAG = re.compile(r"<img\b[^>]*>", re.IGNORECASE)
ALT_ATTR = re.compile(r'alt="([^"]*)"', re.IGNORECASE)
SRC_ATTR = re.compile(r'src="[^"]*"', re.IGNORECASE)


def data_uri(path: Path) -> str:
    mime = mimetypes.guess_type(path.name)[0] or "image/png"
    b64 = base64.b64encode(path.read_bytes()).decode("ascii")
    return f"data:{mime};base64,{b64}"


def main() -> int:
    if not SRC.exists():
        print(f"error: source manual not found: {SRC}", file=sys.stderr)
        return 1

    html = SRC.read_text(encoding="utf-8")
    embedded, missing = [], []

    def replace(match: re.Match) -> str:
        tag = match.group(0)
        alt = ALT_ATTR.search(tag)
        if not alt or not alt.group(1):
            return tag  # no alt name -> leave it alone
        name = alt.group(1)
        img = IMAGES / f"{name}.png"
        if not img.exists():
            missing.append(name)
            return tag
        new_src = f'src="{data_uri(img)}"'
        if SRC_ATTR.search(tag):
            tag = SRC_ATTR.sub(new_src, tag, count=1)
        else:  # no src attribute at all -> add one right after <img
            tag = re.sub(r"<img\b", f"<img {new_src}", tag, count=1,
                         flags=re.IGNORECASE)
        embedded.append(name)
        return tag

    result = IMG_TAG.sub(replace, html)
    OUT.write_text(result, encoding="utf-8")

    for name in embedded:
        print(f"  embedded  {name}.png")
    for name in missing:
        print(f"  MISSING   images/{name}.png (left empty)")
    print(f"\nWrote {OUT.name}  ({len(embedded)} image(s) embedded, "
          f"{len(missing)} missing).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

# Generates src/logview.ico — the LogViewNG application icon.
#
# Motif: a dark rounded "log canvas" tile with colored log lines (grey = info,
# blue = the current/selected line, amber = warning, red = error), echoing the
# canvas minimap. Each icon size is rendered at 8x supersampling and downscaled
# with Lanczos so small sizes stay crisp; tiny sizes (16/24) drop to fewer,
# thicker bars so the motif still reads. All entries are PNG-compressed, which
# every supported Windows version (Vista+) handles.
#
# Usage:  python tools/make_icon.py        (requires Pillow)

import struct
from io import BytesIO
from pathlib import Path

from PIL import Image, ImageDraw

BG = (30, 36, 48, 255)        # dark slate tile
BORDER = (74, 158, 234, 60)   # faint accent rim
GREY = (168, 180, 196, 255)   # ordinary log line
BLUE = (74, 158, 234, 255)    # current-line accent
AMBER = (240, 180, 41, 255)   # warning
RED = (224, 82, 77, 255)      # error

# (color, line length as fraction of the text area) — top to bottom.
BARS_LARGE = [
    (GREY, 0.72),
    (BLUE, 0.94),
    (AMBER, 0.55),
    (GREY, 0.80),
    (RED, 0.64),
    (GREY, 0.42),
]
BARS_SMALL = [
    (BLUE, 0.94),
    (AMBER, 0.60),
    (RED, 0.78),
    (GREY, 0.45),
]


def render(size: int) -> Image.Image:
    ss = 8
    s = size * ss
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    margin = round(s * 0.04)
    radius = round(s * 0.20)
    d.rounded_rectangle([margin, margin, s - 1 - margin, s - 1 - margin],
                        radius=radius, fill=BG)
    d.rounded_rectangle([margin, margin, s - 1 - margin, s - 1 - margin],
                        radius=radius, outline=BORDER, width=max(1, s // 96))

    bars = BARS_LARGE if size >= 32 else BARS_SMALL
    left = s * 0.18
    right_max = s * 0.84
    top = s * 0.22
    bottom = s * 0.78
    n = len(bars)
    bar_h = (bottom - top) / (n * 1.7 - 0.7)   # bar height : gap ≈ 1 : 0.7
    step = bar_h * 1.7
    for i, (color, frac) in enumerate(bars):
        y0 = top + i * step
        d.rounded_rectangle([left, y0, left + (right_max - left) * frac, y0 + bar_h],
                            radius=bar_h / 2, fill=color)

    return img.resize((size, size), Image.LANCZOS)


def main() -> None:
    sizes = [256, 64, 48, 32, 24, 16]
    entries = []
    for sz in sizes:
        buf = BytesIO()
        render(sz).save(buf, "PNG")
        entries.append((sz, buf.getvalue()))

    out = Path(__file__).resolve().parent.parent / "src" / "logview.ico"
    with open(out, "wb") as f:
        f.write(struct.pack("<HHH", 0, 1, len(entries)))  # ICONDIR
        offset = 6 + 16 * len(entries)
        for sz, data in entries:                          # ICONDIRENTRYs
            f.write(struct.pack("<BBBBHHII", sz % 256, sz % 256, 0, 0,
                                1, 32, len(data), offset))
            offset += len(data)
        for _, data in entries:
            f.write(data)
    print(f"wrote {out} ({out.stat().st_size} bytes, sizes {sizes})")


if __name__ == "__main__":
    main()

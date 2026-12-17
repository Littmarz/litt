# Рисует src/litt.ico (нужен Pillow): тёмная плашка и два мятных глаза.
import struct
from io import BytesIO
from pathlib import Path
from PIL import Image, ImageDraw

def draw(s):
    k = 8
    im = Image.new("RGBA", (s * k, s * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    small = s <= 24
    h = round(s * (.75 if small else .66))          # в мелком размере плашка выше, чтобы глаза читались
    y = (s - h) // 2
    d.rounded_rectangle((0, y * k, s * k - 1, (y + h) * k - 1), h * k * .48, fill=(11, 12, 13, 255), outline=(62, 74, 69, 255), width=max(k, s * k // 40))
    w, t = (max(2, round(s * .15)), max(4, round(s * .28))) if small else (s * .13, s * .26)
    gap = max(2, round(s * .22)) if small else s * .2
    x, top = (s - 2 * w - gap) / 2, y + (h - t) / 2
    if small: x, top = round(x), round(top)
    for cx in (x, x + w + gap):
        d.rounded_rectangle((cx * k, top * k, (cx + w) * k - 1, (top + t) * k - 1), w * k / 2, fill=(93, 255, 160, 255))
    return im.resize((s, s), Image.LANCZOS)

sizes = (16, 20, 24, 32, 48, 64, 128, 256)
data = []
for s in sizes:
    b = BytesIO(); draw(s).save(b, "PNG"); data.append(b.getvalue())
out, at = struct.pack("<HHH", 0, 1, len(sizes)), 6 + 16 * len(sizes)
for s, b in zip(sizes, data):
    out += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(b), at); at += len(b)
(Path(__file__).parent.parent / "src" / "litt.ico").write_bytes(out + b"".join(data))

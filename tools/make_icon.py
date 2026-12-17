# Рисует src/island.ico (нужен Pillow). Запускать только если хочется поменять значок.
from pathlib import Path
from PIL import Image, ImageDraw
S = 1024
im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
d.rounded_rectangle((20, 270, S - 20, S - 270), 242, fill=(11, 12, 13, 255), outline=(93, 255, 160, 255), width=56)
for x, h in ((330, 130), (455, 250), (580, 190), (705, 110)):
    d.rounded_rectangle((x - 40, S / 2 - h / 2 - 10, x + 40, S / 2 + h / 2 + 10), 40, fill=(93, 255, 160, 255))
im.save(Path(__file__).parent.parent / "src" / "island.ico", sizes=[(s, s) for s in (16, 20, 24, 32, 48, 64, 128, 256)])

"""Compose tools/ui_shots.c's raw UI canvases (premultiplied RGBA 1920x1080) over a game picture into PNGs."""
import sys
from pathlib import Path
from PIL import Image
d = Path(sys.argv[1]); bg_path = Path(sys.argv[2])
game = Image.open(bg_path).convert("RGB")
w, h = 1920, 1080
k = h // game.height
bg = Image.new("RGB", (w, h), (0, 0, 0))
g = game.resize((game.width * k, game.height * k), Image.NEAREST)
bg.paste(g, ((w - g.width) // 2, (h - g.height) // 2))
for f in sorted(d.glob("*.rgba")):
    ui = Image.frombytes("RGBA", (w, h), f.read_bytes())
    r, gg, b, a = ui.split()
    # premultiplied over: out = ui + bg * (1 - a)
    inv = a.point(lambda v: 255 - v)
    out = Image.merge("RGB", [Image.composite(Image.new("L", (w, h), 0), c, Image.new("L", (w, h), 0)) for c in bg.split()])
    chans = []
    for uc, bc in zip((r, gg, b), bg.split()):
        from PIL import ImageChops
        chans.append(ImageChops.add(uc, ImageChops.multiply(bc, inv)))
    Image.merge("RGB", chans).save(f.with_suffix(".png"))
    f.unlink()
    print(f.with_suffix(".png").name)

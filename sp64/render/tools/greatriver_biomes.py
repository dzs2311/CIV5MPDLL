"""Procedural Great River banks. Use the same BC3 encoder as greatriver_bank_textures.py."""
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw

sys.path.append(r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

out = Path(__file__).resolve().parents[4] / "GreatRiver" / "SP Great River" / "Art" / "Decals"
out.mkdir(parents=True, exist_ok=True)
W, H = 2048, 256
rng = np.random.default_rng(72811)
y, x = np.mgrid[:H, :W]
v = y / H
noise = rng.normal(0, 6, (H, W))
for count, strength in [(4, 6), (11, 5), (31, 4), (79, 3), (143, 2)]:
    noise += strength * np.sin(x * (2*np.pi*count/W) + v * rng.uniform(-22,22) + rng.random()*6)
edge = .565 + .025*np.sin(x*.012271846) + noise*.001
a = np.clip((v-edge)/.18, 0, 1)
wet = np.clip((v-.74)/.25, 0, 1)[:,:,None]
for name, soil, grass, stones in [
    ("meadow", [154,132,87], [106,123,49], 480),
    ("steppe", [178,149,99], [155,144,69], 620),
    ("rock", [145,137,121], None, 1600)]:
    rgb = np.array(soil)*(1-.46*wet) + noise[:,:,None]
    im = Image.fromarray(np.clip(rgb,0,255).astype("uint8"))
    draw = ImageDraw.Draw(im)
    for i in range(stones):
        px, py = rng.integers(0,W), rng.integers(152,H)
        r = int(rng.integers(1, 9 if not grass else 5))
        tone = np.array(soil)*rng.uniform(.65,1.2)*(1-.38*(py-152)/104)
        for dx in (-W,0,W):
            for shift, light in [(2,.53),(0,1),(-1,1.16)]:
                draw.ellipse((px+dx-r,py-r//2+shift,px+dx+r,py+r//2+shift),
                             fill=tuple(np.minimum(255,tone*light).astype(int)))
    if grass:
        for i in range(270):
            cx = rng.integers(W)
            cy = int(184 + 10*np.sin(cx*2*np.pi*7/W) + rng.normal(0,8))
            for j in range(22):
                px = int(cx + rng.normal(0,9)) % W
                py = int(cy + rng.normal(0,4))
                tint = np.array(grass)*rng.uniform(.68,1.4)
                draw.line((px,py,px+int(rng.integers(-4,5)),py-int(rng.integers(3,14))),
                          fill=tuple(tint.astype(int)), width=2)
    im.putalpha(Image.fromarray((a*a*(3-2*a)*255).astype("uint8")))
    write_dds_dxt5(im, str(out / ("sp_bank_"+name+"_d.dds")))

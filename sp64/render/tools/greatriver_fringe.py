"""Generate original bank vegetation and gravel decals. Same BC3 tool as banks."""
from pathlib import Path
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.append(r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

OUT = Path(__file__).resolve().parents[4] / "GreatRiver" / "SP Great River" / "Art" / "Decals"
OUT.mkdir(parents=True, exist_ok=True)
N = 768
KINDS = ("reed", "sedge", "gravel", "scrub", "shingle", "sandstone")


def color(base, light):
    return tuple(int(min(255, v*light)) for v in base) + (255,)


def patch(kind):
    rng = np.random.default_rng(8023+KINDS.index(kind))
    dry = kind in ("scrub", "sandstone")
    grass = kind in ("reed", "sedge", "scrub")
    base = (173, 138, 90) if dry else (129, 122, 104)
    green = dict(reed=(100, 123, 48), sedge=(136, 140, 58), scrub=(151, 137, 68))
    img = Image.new("RGBA", (N, N))
    shadow = Image.new("L", img.size)
    shade = ImageDraw.Draw(shadow)
    draw = ImageDraw.Draw(img)
    groups = [(382, 348), (252, 456), (500, 460), (504, 240), (224, 300)]
    rng.shuffle(groups)

    def point(spread):
        cx, cy = groups[rng.choice(5, p=[.39, .25, .18, .12, .06])]
        return int(cx+rng.normal(0, spread)), int(cy+rng.normal(0, spread))

    # Faceted gravel with a shaded foot, light upper rim and smaller outliers.
    rocks = []
    for _ in range(72 if grass else 165):
        x, y = point(78)
        if np.hypot(x-384, y-384) > 292:
            continue
        r = rng.uniform(5, 14) + rng.random()**5 * (19 if grass else 48)
        rocks.append((y, x, r))
    for y, x, r in sorted(rocks):
        shade.ellipse((x-r, y-.5*r, x+1.28*r, y+1.01*r), fill=164)
        az = rng.uniform(0, 6)
        points = []
        for angle in az+np.arange(8)*np.pi/4:
            radius = rng.uniform(.78, 1.13)*r
            points.append((x+radius*np.cos(angle), y+.74*radius*np.sin(angle)))
        tone = rng.uniform(.70, 1.27)
        inner = [(x+(a-x)*.57-r*.12, y+(b-y)*.49-r*.18) for a,b in points]
        for j, (a,b) in enumerate(points):
            slope = .84-.25*(a-x)/r-.56*(b-y)/r
            draw.polygon([points[j-1], points[j], inner[j], inner[j-1]], color(base, tone*slope))
        draw.polygon(inner, color(base, tone*1.26))
    if grass:
        for y,x in sorted(point(58)[::-1] for _ in range(16 if dry else 34)):
            if np.hypot(x-384, y-384)>235:
                continue
            length = rng.uniform(42, 116)
            shade.ellipse((x-40,y-23,x+54,y+46), fill=158)
            for j in range(38):
                angle = rng.uniform(0, 2*np.pi)
                lean = length*rng.uniform(.36, 1.06)
                dx,dy = lean*np.cos(angle), .68*lean*np.sin(angle)-length*.22
                mx,my = x+.44*dx, y+.49*dy-length*.17
                w = rng.uniform(2, 6)
                tip = (x+dx,y+dy)
                tone = rng.uniform(.51, 1.30) + j*.007
                draw.polygon([(x,y),(mx-w,my+2),tip,(mx+w,my-2)],color(green[kind],tone))
                draw.line([(mx,my),tip],color(green[kind],tone*1.28),width=2)
                if kind=="reed" and j%11==0:
                    draw.line([tip,(tip[0]+2,tip[1]-11)],(198,165,87,255),width=4)
    under = Image.new("RGBA", img.size, (49, 41, 27))
    under.putalpha(shadow.filter(ImageFilter.GaussianBlur(12)))
    return Image.alpha_composite(under, img).resize((256,256), Image.LANCZOS)


if __name__=="__main__":
    for kind in KINDS:
        write_dds_dxt5(patch(kind), str(OUT / ("sp_fringe_"+kind+"_d.dds")))

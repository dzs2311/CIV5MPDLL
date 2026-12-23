# Convert greatrivershot's raw RGBA output to PNG and overlay the pointy-top hex grid
# for the 8-tile prototype chain.  The grid is a preview annotation only; it is not
# part of the renderer's output.
#
# usage: python grid_preview.py IN.rgba OUT.png [WIDTH HEIGHT]
import math
import sys

from PIL import Image, ImageDraw


def main():
    src, dst = sys.argv[1], sys.argv[2]
    w = int(sys.argv[3]) if len(sys.argv) > 3 else 960
    h = int(sys.argv[4]) if len(sys.argv) > 4 else 600
    im = Image.frombytes("RGBA", (w, h), open(src, "rb").read()).convert("RGB")
    dr = ImageDraw.Draw(im, "RGBA")

    # Same world constants as greatrivershot.cpp / water_util::downCamera.
    H, z = 600.0, 10.117
    ys = 1.0 / math.tan(math.radians(15.0))
    xs = ys * h / w
    scale_x = xs / (H - z)
    scale_y = ys / (H - z)
    # Mean of the 8 prototype tile centres (tileCentres() in greatrivershot.cpp).
    mean_x, mean_y = 196.0, 249.4152
    sx, sy = 64.0, 64.0 * 0.8660254
    R = 64.0 / math.sqrt(3.0)

    def project(x, y):
        nx = (x - 0.0) * scale_x
        ny = (y - 0.0) * scale_y
        return (w * 0.5 + nx * w * 0.5, h * 0.5 - ny * h * 0.5)

    for row in range(0, 8):
        for col in range(-1, 9):
            cx = (col + (0.5 if row & 1 else 0.0)) * sx - mean_x
            cy = row * sy - mean_y
            pts = []
            for k in range(6):
                a = math.radians(60 * k - 90)
                pts.append(project(cx + R * math.cos(a), cy + R * math.sin(a)))
            dr.line(pts + [pts[0]], fill=(245, 245, 220, 55), width=1)
    im.save(dst)


if __name__ == "__main__":
    main()

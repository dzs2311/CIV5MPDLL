"""Build SP64 decorative bank channels with the bank pack's BC3 encoder."""
from pathlib import Path
import sys
import numpy as np
from PIL import Image

sys.path.append(r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

OUT = Path(__file__).resolve().parents[3] / "(1) CIV5MPDLL" / "ART" / "Decals"
H, W = 128, 512
y, x = np.mgrid[:H, :W]
u, v = x / (W - 1), 2*y / (H - 1) - 1


def smooth(t):
    t = np.clip(t, 0, 1)
    return t*t*(3-2*t)


def mix(a, b, weight):
    return np.asarray(a) + (np.asarray(b)-a)*weight[..., None]


def channel(shape, dry):
    rng = np.random.default_rng(2491 + shape)
    noise = rng.normal(size=u.shape)
    s = np.sin
    ripple = s(31*u + 5*v) + .46*s(77*u - 8*v) + .23*s(186*u + 19*v)
    # v increases away from the river. Keep both wrap boundaries clear.
    centre = .12*s(10*u + shape) + .062*ripple
    width = .30 + .055*s(17*u+shape) + .032*s(40*u) + .04*s(7*u)
    fade = smooth(u*13)*smooth((1-u)*13)
    if shape == 1:
        centre += .28*s(7*u)*smooth(3*u)
        width *= 1-smooth((u-.24)/.55)
        fade *= 1-smooth((u-.56)/.22)
    d = abs(v-centre) - width
    if shape == 2:
        t = smooth((u-.25)/.43)
        axis = centre*(1-t) + t*(.70+.05*s(24*u)) + .018*ripple
        branch = abs(v-axis) - .205*(1-smooth((u-.52)/.34))
        d = np.minimum(d, branch+smooth((u-.76)/.16))
    if shape == 3:
        # Split around an uneven spindle of exposed gravel.
        delta = (u-.53)/.24
        lens = np.sqrt(np.clip(1-delta**2, 0, 1))
        d = abs(abs(v-centre*.66)-.37*lens) - (width-.095*lens)
    d += noise*.013 + .018*s(133*u+11*v)
    depth = smooth((.055-d)/.32)
    water = mix([115,139,132] if dry else [109,143,143],
                [55,83,88] if dry else [41,77,88], depth)
    glint = np.maximum(0, s(v*71 + 3*ripple + 9*u)-.70)*smooth(.5+.5*s(49*u))
    water += (noise*3 + 3*ripple + 43*glint)[..., None]
    sand = [199,169,119] if dry else [159,147,102]
    soil = mix([97,78,57] if dry else [69,76,52], sand, smooth(d/.18))
    soil += (noise*12 + 6*ripple + 24*(noise>1.65))[..., None]
    rgb = mix(soil, water, smooth((.045-d)/.10))
    alpha = (1-smooth((d-.035)/.26))*(.93-.31*smooth(d/.22))
    alpha *= fade*smooth((.97-abs(v))/.19)
    pixels = np.dstack((rgb, 255*alpha))
    return Image.fromarray(np.clip(pixels, 0, 255).astype('uint8'), 'RGBA')


if __name__ == "__main__":
    for shape, suffix in enumerate(("", "_creek", "_fork", "_bar")):
        for dry in (False, True):
            name = "sp_rill" + suffix + ("_dry" if dry else "") + "_d.dds"
            write_dds_dxt5(channel(shape, dry), str(OUT / name))

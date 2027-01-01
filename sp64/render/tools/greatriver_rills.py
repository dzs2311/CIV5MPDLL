"""Build SP64 decorative bank channels with the bank pack's BC3 encoder."""
from pathlib import Path
import sys
import numpy as np
from PIL import Image

sys.path.append(r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

OUT = Path(__file__).resolve().parents[4] / "GreatRiver" / "SP Great River" / "Art" / "Decals"
OUT.mkdir(parents=True, exist_ok=True)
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
    # Broad mouth under the water fade, narrowing to a soft inland tip.
    width *= 1.24-.94*smooth((u-.16)/.82)
    fade *= 1-smooth((u-.70)/.28)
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
        delta = (u-.43)/.18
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


def sediment(kind, dry):
    """V runs from the wet margin to the landward edge of the shelf."""
    rng = np.random.default_rng(8137 + kind)
    s = np.sin
    grain = rng.normal(size=u.shape)
    ripple = .026*s(23*u + 2*v) + .014*s(77*u + 6*v) + .007*s(198*u)
    ridge = v + ripple + .04*s(9*u) + grain*.009
    lens = np.sqrt(np.clip(1-((u-.5)*2)**2, 0, 1))
    wet = [122,100,74] if dry else [85,81,61]
    sand = [218,183,125] if dry else [187,162,112]
    pool = [124,140,127] if dry else [78,116,116]
    if kind == 0:
        # Laterally accreted scrolls with a pale, uneven high-water line.
        inset = (ridge+.91)/(lens+.13)
        bands = .10*s(19*inset+3*u)+.05*s(48*inset+4*u)
        rgb = mix(wet, sand, np.clip(.23+smooth(inset*1.8)*.58+bands, 0, 1))
        rgb = mix(rgb, pool, .46*(1-smooth(inset*4)))
        alpha = .80*(1-smooth((inset-1.05)/.57))
    elif kind == 1:
        # A tapered point bar with a narrow backwater on its inland side.
        axis = ridge + .31*s(3.14*u) - .03
        width = (.50+.20*s(5*u))*lens
        d = abs(axis)-width
        rgb = mix(sand, wet, smooth((d+.27)/.32))
        rgb = mix(rgb, pool, smooth((d+.03)/.09))
        alpha = .91*(1-smooth((d-.06)/.18))
    elif kind == 2:
        axis = ridge + .16*s(8*u)
        d = abs(axis)-(.33+.12*s(11*u))*lens
        rgb = mix(wet, sand, smooth((d+.08)/.28))
        if dry:
            # Dry channel floor, scattered darker pockets.
            rgb = mix(rgb, [179,144,97], 1-smooth((d+.20)/.17))
        else:
            rgb = mix(rgb, pool, 1-smooth((d+.06)/.13))
            rgb = mix(rgb, [48,79,73], .73*(1-smooth((d+.33)/.29)))
        alpha = .81*(1-smooth((d-.03)/.28))*smooth(lens*3)
    else:
        # Broken undercut lip above a narrow band of shadow.
        d = ridge+.18+.055*s(45*u+v)
        rgb = mix(np.array(wet)*.67, sand, smooth((d+.03)/.22))
        alpha = (.66-.29*smooth(d/.25))*(1-smooth((abs(d)-.17)/.48))
    stria = 3*s(37*ridge+6*u) + 2*s(81*ridge+17*u)
    rgb += (stria + grain*8 + 17*(grain>1.72))[..., None]
    alpha *= smooth(u*6)*smooth((1-u)*6)*smooth((.97-abs(v))/.22)
    return Image.fromarray(np.clip(np.dstack((rgb, 255*alpha)), 0, 255).astype('uint8'), 'RGBA')


if __name__ == "__main__":
    for kind, suffix in enumerate(("fan", "shoal", "oxbow", "cut")):
        for dry in (False, True):
            name = "sp_silt_" + suffix + ("_dry" if dry else "") + "_d.dds"
            write_dds_dxt5(sediment(kind, dry), str(OUT / name))
    for shape, suffix in enumerate(("", "_creek", "_fork", "_bar")):
        for dry in (False, True):
            name = "sp_rill" + suffix + ("_dry" if dry else "") + "_d.dds"
            write_dds_dxt5(channel(shape, dry), str(OUT / name))

"""Procedural tidal deposits. U increases seaward, V away from the main channel."""
from pathlib import Path
import sys
import numpy as np
from PIL import Image

sys.path.append(r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

OUT = Path(__file__).resolve().parents[4] / "GreatRiver" / "SP Great River" / "Art" / "Decals"
OUT.mkdir(parents=True, exist_ok=True)
v, u = np.mgrid[0:1:256j, 0:1:512j]


def smooth(t):
    t = np.clip(t, 0, 1)
    return t*t*(3-2*t)


def mix(a, b, w):
    return np.asarray(a)+(np.asarray(b)-a)*w[..., None]


def delta(broad, dry):
    rng = np.random.default_rng(42017+int(broad))
    grain = rng.normal(size=u.shape)
    s = np.sin
    phase = 2.3 if broad else .3
    # Small irregularities are shared by the bar edges and the channels.
    wave = .014*s(31*u+phase+3*v)+.006*s(89*u+7*v)+.002*s(155*u-11*v)
    y = v+wave+.003*grain
    axis = .06+.50*smooth((u-.09)/.73)+.043*s(11*u+phase)-.14*smooth((u-.68)/.32)
    d = abs(y-axis)-(.072+.020*s(15*u+phase)+.039*u)
    if broad:
        fork = smooth((u-.36)/.53)
        branch = axis-.34*fork+.013*s(28*u)
        d = np.minimum(d, abs(y-branch)-.062+.32*(1-smooth((u-.23)/.19)))
    # A fringe of wet silt, then shallow water and a darker current.
    wet = [126,102,70] if dry else [87,87,60]
    sand = [220,183,124] if dry else [191,168,117]
    shore = mix(wet, sand, smooth(d/.105))
    bars = s(49*d+8*u)+.45*s(110*d+3*v)
    shore += (7*bars+grain*9)[..., None]
    if not dry:
        pockets = s(41*u+9*v)*s(35*v-7*u)+.4*s(91*u+23*v)+.14*grain
        plants = smooth((pockets+.29)*1.5)*smooth(d/.12)*(1-smooth((u-.53)/.36))
        shore = mix(shore, [102,119,55]+grain[..., None]*16, plants*.84)
    pool = mix([125,154,143], [53,90,98] if not dry else [67,97,97],
               smooth((.02-d)/.10))
    pool += (grain*2.4 + 3*s(100*y-12*u))[..., None]
    rgb = mix(shore, pool, 1-smooth((d+.012)/.038))
    # Shoal tips drown at different distances, with no straight atlas edge.
    tip = .89+.034*s(18*y+phase)+.016*s(47*y)+.052*(1-smooth(d/.12))
    alpha = (.92-.28*smooth(d/.14))*(1-smooth((u-tip)/.097))
    alpha *= smooth((u-.02)/.18)*smooth(v/.075)*smooth((1-v)/.15)
    alpha *= 1-smooth((d-.097)/.165)
    alpha *= smooth((1-u)/.035)
    return Image.fromarray(np.clip(np.dstack((rgb,alpha*255)),0,255).astype('uint8'), 'RGBA')


if __name__ == "__main__":
    for i, name in enumerate(("reed", "sand", "fork", "fan")):
        write_dds_dxt5(delta(i>=2, i%2), str(OUT / ("sp_delta_"+name+"_d.dds")))

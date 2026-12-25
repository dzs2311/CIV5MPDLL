# Generates the Great River bank decal textures (v2): a dedicated lake-shore bank look.
#   sp_lakeshore_bank_d.dds   sandy soil bank, alpha fades to the land side
#   sp_bank_transition_d.dds  thin-river bank look (U=0) blended into the lake-shore look (U=1)
# 2048x256 DXT5 DDS with full mips. Inputs: riverbank_d.dds (detail + thin-river look),
# euro_coast_d.dds (sand tone). Periodic in U so the strips tile seamlessly.
import math, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

ext = sys.argv[1] if len(sys.argv) > 1 else r"F:\c5-64bit-work\decal_extract"
outdir = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), "..", "..", "..", "(1) CIV5MPDLL", "ART", "Decals")
outdir = os.path.abspath(outdir); os.makedirs(outdir, exist_ok=True)

rb = Image.open(os.path.join(ext, "riverbank_d.dds")).convert("RGBA")
W, H = rb.size
rb_np = np.asarray(rb).astype(np.float32) / 255.0
coast = np.asarray(Image.open(os.path.join(ext, "euro_coast_d.dds")).convert("RGB").resize((512, 256), Image.LANCZOS)).astype(np.float32) / 255.0
coast_tiled = np.tile(coast, (1, 4, 1))
v = np.linspace(0.0, 1.0, H)[:, None]

# deterministic periodic noise in u (integer cycles across 2048) and v
rng = np.random.default_rng(20261225)
def pnoise(cycles, amp, vcyc=0.0, phase=0.0):
    u = np.linspace(0, 2*math.pi, W, endpoint=False)[None, :]
    return amp * np.sin(cycles * u + phase + vcyc * v * 2 * math.pi)

detail = np.zeros((H, W), dtype=np.float32)
for c, a in [(3, 0.25), (7, 0.18), (13, 0.12), (29, 0.08), (61, 0.05)]:
    detail += pnoise(c, a, rng.uniform(-1, 1), rng.uniform(0, 6.28))
grain = np.zeros((H, W), dtype=np.float32)
for c, a in [(97, 0.05), (151, 0.04), (211, 0.03)]:
    grain += pnoise(c, a, rng.uniform(-1, 1), rng.uniform(0, 6.28))

# ragged water edge: threshold v varies with a periodic 1-D noise in u
edge = 0.56 + 0.060 * (0.6 * np.sin(1 * np.linspace(0, 2*math.pi, W, endpoint=False) + 0.3) +
                      0.4 * np.sin(4 * np.linspace(0, 2*math.pi, W, endpoint=False) + 1.1))
edge = edge[None, :] + 0.035 * detail
alpha_lake = np.clip((v - edge) / 0.22, 0, 1)
alpha_lake = alpha_lake * alpha_lake * (3 - 2 * alpha_lake)
# the lowest rows near the water are fully opaque
alpha_lake = np.clip(alpha_lake, 0, 1)

# lake-shore colour: river-bank soil lightened toward the coast sand, with the
# riverbank texture's own luminance detail kept and periodic noise on top
rb_lum = rb_np[:, :, :3].mean(axis=2)
rb_lum = rb_lum / max(1e-3, rb_lum.mean())
coast_lum = coast_tiled.mean(axis=2)
coast_lum = coast_lum / max(1e-3, coast_lum.mean())
soil = np.array([0.60, 0.52, 0.38], dtype=np.float32)
sand = np.array([0.80, 0.72, 0.58], dtype=np.float32)
base = soil * 0.62 + sand * 0.38
lum = 0.65 * (0.6 * rb_lum + 0.4 * coast_lum) + 0.35 * (1.0 + detail) + 0.15 * grain
lake_rgb = base[None, None, :] * lum[:, :, None]
wet = np.clip((v - 0.78) / 0.22, 0, 1)
lake_rgb = lake_rgb * (1.0 - 0.22 * wet)[:, :, None]
lake = Image.fromarray((np.dstack([np.clip(lake_rgb, 0, 1), alpha_lake]) * 255.0 + 0.5).astype(np.uint8), "RGBA")
write_dds_dxt5(lake, os.path.join(outdir, "sp_lakeshore_bank_d.dds"))
lake.save(os.path.join(outdir, "sp_lakeshore_bank_d.png"))

# transition: riverbank look at U=0 -> lake-shore look at U=1 (noisy ramp)
u = np.linspace(0.0, 1.0, W)[None, :]
t = np.clip((u - 0.20) / 0.60 + 0.12 * detail + 0.08 * grain, 0, 1)
t = t * t * (3 - 2 * t)
trans_rgb = rb_np[:, :, :3] * (1 - t[:, :, None]) + lake_rgb * t[:, :, None]
trans_a = rb_np[:, :, 3] * (1 - t) + alpha_lake * t
trans = Image.fromarray((np.dstack([np.clip(trans_rgb, 0, 1), np.clip(trans_a, 0, 1)]) * 255.0 + 0.5).astype(np.uint8), "RGBA")
write_dds_dxt5(trans, os.path.join(outdir, "sp_bank_transition_d.dds"))
trans.save(os.path.join(outdir, "sp_bank_transition_d.png"))
print("written to", outdir)

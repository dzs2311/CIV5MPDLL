# Generates the Great River bank decal textures (v3: light lake-shore sand bank).
#   sp_lakeshore_bank_d.dds   sand/gravel lake-shore look, soft alpha toward land
#   sp_bank_transition_d.dds  thin-river bank look (U=0) blended into the lake-shore look (U=1)
# 2048x256 DXT5 DDS with full mips. Inputs: riverbank_d.dds (thin-river look / soil),
# euro_coast_d.dds (the install's coast sand, the lake-shore tone). Periodic in U so
# the strips tile seamlessly.
import math, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

ext = sys.argv[1] if len(sys.argv) > 1 else r"F:\c5-64bit-work\decal_extract"
root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..", "..", "GreatRiver"))
outdir = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "SP Great River", "Art", "Decals")
preview = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "art_source", "Decals")
os.makedirs(preview, exist_ok=True)
outdir = os.path.abspath(outdir); os.makedirs(outdir, exist_ok=True)

rb = Image.open(os.path.join(ext, "riverbank_d.dds")).convert("RGBA")
W, H = rb.size
rb_np = np.asarray(rb).astype(np.float32) / 255.0
coast = np.asarray(Image.open(os.path.join(ext, "euro_coast_d.dds")).convert("RGB").resize((512, 256), Image.LANCZOS)).astype(np.float32) / 255.0
coast_tiled = np.tile(coast, (1, 4, 1)).copy()
v = np.linspace(0.0, 1.0, H)[:, None]
u = np.linspace(0.0, 1.0, W, endpoint=False)[None, :]

# deterministic periodic detail (integer cycles across U so strips tile)
rng = np.random.default_rng(20261225)
detail = np.zeros((H, W), dtype=np.float32)
for c, a in [(3, 0.28), (7, 0.20), (13, 0.13), (29, 0.09), (61, 0.06), (97, 0.05), (151, 0.04)]:
    detail += a * np.sin(c * 2 * math.pi * u + rng.uniform(0, 6.28) + rng.uniform(-1, 1) * v * 2 * math.pi)

# lake-shore colour: the coast sand itself, kept bright; its own detail dominates,
# a light periodic grain on top, a little wet soil toward the water edge.
lum = 1.0 + 0.22 * detail
# warm golden sand, distinctly brighter than soil and warmer than grass
lake_rgb = coast_tiled * lum[:, :, None] * np.array([1.02, 0.96, 0.84], dtype=np.float32)[None, None, :]
wet = np.clip((v - 0.70) / 0.30, 0, 1)
soil = rb_np[:, :, :3]
# a darker damp band along the water edge gives the bank depth
mix = (wet ** 2) * 0.55
lake_rgb = lake_rgb * (1 - mix[:, :, None]) + (soil * 0.92) * mix[:, :, None]

# soft irregular alpha edge: the land-side boundary is smooth, slightly ragged
edge = 0.56 + 0.035 * (0.6 * np.sin(2 * math.pi * u + 0.4) + 0.4 * np.sin(8 * math.pi * u + 1.3)) + 0.020 * detail
alpha_lake = np.clip((v - edge) / 0.24, 0, 1)
alpha_lake = alpha_lake * alpha_lake * (3 - 2 * alpha_lake)
lake = Image.fromarray((np.dstack([np.clip(lake_rgb, 0, 1), alpha_lake]) * 255.0 + 0.5).astype(np.uint8), "RGBA")
write_dds_dxt5(lake, os.path.join(outdir, "sp_lakeshore_bank_d.dds"))
lake.save(os.path.join(preview, "sp_lakeshore_bank_d.png"))

# transition: thin-river bank look at U=0 -> lake-shore bank look at U=1 (noisy ramp)
t = np.clip((u - 0.18) / 0.62 + 0.12 * detail, 0, 1)
t = t * t * (3 - 2 * t)
trans_rgb = rb_np[:, :, :3] * (1 - t[:, :, None]) + lake_rgb * t[:, :, None]
trans_a = rb_np[:, :, 3] * (1 - t) + alpha_lake * t
trans = Image.fromarray((np.dstack([np.clip(trans_rgb, 0, 1), np.clip(trans_a, 0, 1)]) * 255.0 + 0.5).astype(np.uint8), "RGBA")
write_dds_dxt5(trans, os.path.join(outdir, "sp_bank_transition_d.dds"))
trans.save(os.path.join(preview, "sp_bank_transition_d.png"))
print("written to", outdir)
print("lake mean rgb", float(lake_rgb[..., 0].mean()), float(lake_rgb[..., 1].mean()), float(lake_rgb[..., 2].mean()), "alpha mean", float(alpha_lake.mean()))

# Generates the Great River bank decal textures used by srv_greatriver_decals.h
#   sp_lakeshore_bank_d.dds   lake-shore bank look (sand/soil, same alpha profile as riverbank_d.dds)
#   sp_bank_transition_d.dds  thin-river bank look (U=0) blended into the lake-shore look (U=1)
# Inputs are the stock textures extracted from the game install:
#   riverbank_d.dds  (Resource/DX9/DecalTextures.fpk)
#   euro_coast_d.dds (Resource/DX9/TerrainTextures.fpk)
# Outputs are 2048x256 DXT5 DDS with full mip chains (Civ5 decal layout),
# written next to the mod's ART/Decals folder. Requires Pillow + numpy and the
# Civ5 DDS encoder dds_encode.py (E:\CIV5MOD\21_art_tools\scripts).
import math, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, r"E:\CIV5MOD\21_art_tools\scripts")
from dds_encode import write_dds_dxt5

ext = sys.argv[1] if len(sys.argv) > 1 else r"F:\c5-64bit-work\decal_extract"
outdir = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), "..", "..", "..", "(1) CIV5MPDLL", "ART", "Decals")
outdir = os.path.abspath(outdir)
os.makedirs(outdir, exist_ok=True)

rb = Image.open(os.path.join(ext, "riverbank_d.dds")).convert("RGBA")
W, H = rb.size                                      # 2048 x 256
rb_np = np.asarray(rb).astype(np.float32) / 255.0
alpha = rb_np[:, :, 3]

coast = Image.open(os.path.join(ext, "euro_coast_d.dds")).convert("RGB")
sand_small = np.asarray(coast.resize((512, 256), Image.LANCZOS)).astype(np.float32) / 255.0
sand_tiled = np.tile(sand_small, (1, 4, 1))         # 256 x 2048 x 3
v = np.linspace(0.0, 1.0, H)[:, None]               # row 0 = V=0 (land side), row H-1 = V=1 (water edge)
wet = np.clip((v - 0.70) / 0.30, 0, 1)
sand_rgb = sand_tiled * (1.0 - 0.30 * wet)[:, :, None]
mix_soil = (wet ** 2) * 0.35
sand_rgb = sand_rgb * (1 - mix_soil[:, :, None]) + rb_np[:, :, :3] * mix_soil[:, :, None]

lake = Image.fromarray((np.dstack([np.clip(sand_rgb, 0, 1), alpha]) * 255.0 + 0.5).astype(np.uint8), "RGBA")
write_dds_dxt5(lake, os.path.join(outdir, "sp_lakeshore_bank_d.dds"))
lake.save(os.path.join(outdir, "sp_lakeshore_bank_d.png"))

u = np.linspace(0.0, 1.0, W)[None, :]
rng = np.random.default_rng(20261225)
noise = np.zeros((H, W), dtype=np.float32)
for f, a in [(1, 0.6), (3, 0.3), (7, 0.1)]:
    noise += a * np.sin(2 * math.pi * (u * f + v * 0.5) + rng.uniform(0, 2 * math.pi))
t = np.clip((u - 0.18) / 0.64 + 0.10 * noise, 0, 1)
t = t * t * (3 - 2 * t)
trans_rgb = rb_np[:, :, :3] * (1 - t[:, :, None]) + sand_rgb * t[:, :, None]
trans = Image.fromarray((np.dstack([np.clip(trans_rgb, 0, 1), alpha]) * 255.0 + 0.5).astype(np.uint8), "RGBA")
write_dds_dxt5(trans, os.path.join(outdir, "sp_bank_transition_d.dds"))
trans.save(os.path.join(outdir, "sp_bank_transition_d.png"))
print("written to", outdir)

# SP64 model normal maps

For a diffuse file named `ship_diff.dds`, import `ship_diff_sp64_normal.dds`
into the mod VFS. Use the same UVs and mip chain. The suffix is reserved for
this feature. Ordinary stock normal maps are never selected implicitly.

The renderer reads linear unsigned RG tangent-space XY and reconstructs
positive Z. Flat is (128,128,255). Prefer BC5 UNORM or 32-bit RGBA/BGRA.
BC1 and BC3 also work. Alpha is ignored. Missing or invalid maps fall back
to stock rendering. Restart after replacing files.

For other filenames call the same C++ API before preparing the first model
on a landmark ModelRenderer or a unit ModelCache (UnitRenderer::models()
after open). Use lowercase VFS basenames.

```cpp
renderer.normalMaps.bind("stone_diff.dds", "stone_n.dds", 0.85f);
units.models()->normalMaps.bind("ship.dds", "ship_n.dds", 1.f, -1.f);
```

Strength is limited to 0 through 2. Zero disables discovery for that diffuse.
A negative fourth argument flips green. Explicit bindings take precedence.

Only the main scene colour pass for GR2 landmarks and units is affected.
The extra depth-equal draw uses the original vertex shader and transforms,
reconstructs the surface tangent frame from screen derivatives and applies
a bounded diffuse lighting change with a fixed light direction. It leaves
alpha, depth, stock specular and reflections alone. Reserve PS t15 and b11
during these model passes. No change to CPU replay meshes, water effects,
shadow masks or reflection passes.

With ServerRenderer=1 and ServerUnits=0, leave hook_units and hook_models
enabled and unit_filter on auto. The server reads the material table and
suffixes from the active VFS on a worker. The compositor matches the original
scene shader pair and diffuse texture identity. It replays only the matched
indexed draw with the same vertex shader, bones and instance range. No server
unit placement, animation or combat is enabled. Deploy server.exe and
shell_composite.dll together. Look for "native unit normals: loaded" and
"native unit normals: first match" in the compositor log. A loaded material
alone does not prove a draw matched.

Native transport has a 64 MiB budget for the table and uncompressed DDS
payloads as stored (block compression is preserved), up to 256 entries.
Textures sharing a content identity should use the same normal map.
Custom shaders and unrecognised diffuse textures keep their original drawing.

Run c5r_units_test_normal_maps for the WARP tests of both UV layouts.

## Mod SQL registration

Both renderers read the optional table at startup. Explicit rows override
suffix discovery. Include the table definition in the mod's UpdateDatabase SQL.

```sql
-- SP64 optional material bindings
CREATE TABLE IF NOT EXISTS SP64_ModelMaterials (
    DiffuseTexture TEXT PRIMARY KEY,
    NormalTexture TEXT NOT NULL,
    NormalStrength REAL NOT NULL DEFAULT 1,
    FlipGreen INTEGER NOT NULL DEFAULT 0
);
INSERT OR REPLACE INTO SP64_ModelMaterials (DiffuseTexture, NormalTexture, NormalStrength, FlipGreen)
VALUES ('Stone_Diff.dds', 'Stone_Normal.dds', 0.85, 0);
```

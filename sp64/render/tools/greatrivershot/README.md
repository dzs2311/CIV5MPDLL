# greatrivershot

Offline prototype for the Great River renderer (see `greatrivershot.cpp`).

- Builds a tile-centre river path from an 8-tile chain (pointy-top hex, 64 world units
  flat-to-flat, 64*0.866 in y), samples it with Catmull-Rom and tessellates one
  continuous ribbon (default width 36 units, `--ribbon-width` overrides).
- Draws only the ribbon with the stock river WaterShader through `c5r::water::Renderer`
  (real shader/art inputs from the installed game, `ocean=false`, `rivers=true`).
- The prototype also draws a narrow tributary along three hex edges, a tapered connector
  from the Great River centreline to the hex vertex where it arrives, and a smoothly
  flared mouth (width uses smoothstep over the last two segments).  The edge-line
  tributary is still prototype geometry, not the stock edge-river mesh.
- Clears the render target to a flat land colour; terrain and the bank material are not
  part of this prototype yet.
- Writes width*height*4 raw RGBA (top-left origin) to `--out`; convert to PNG externally.

```
greatrivershot --exe <CivilizationV_DX11.exe> --game <install root> --out out.rgba \
             [--width 960] [--height 600] [--ribbon-width 36]
```

`grid_preview.py IN.rgba OUT.png [W H]` converts the raw RGBA to PNG and overlays the
prototype's hex grid (preview annotation only, not renderer output).

Build (from `sp64/render`):

```
python build.py --target greatrivershot --config Release
```

`C5_EXE_TABLES` must point at the repository's `exe-tables` folder (or be set in
`deps/local-settings.ini`) so `render/build.py` can emit `vp_exe_tables.gen.h`.

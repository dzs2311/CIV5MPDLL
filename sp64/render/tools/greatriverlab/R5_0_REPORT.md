# R5.0 bank isolation

Set SP_GR_LAYERS before starting the lab or server. Unset or empty enables
all layers. Uppercase letters combine (KA for banks and rills). Use 0 for
no decals. Filtering occurs after placement, so hidden details still reserve
space. Restart with the variable unset to restore the full view.

Mode 1 live replay in BuildTemp/R4-runs/layers50 produced K banks (43),
A rills (3), B sediment (18), C fringe (23), D delta (6). Each isolated
list matched its subset of the full export. All six variants including 0
preserved identical water mesh bytes.

Median diffuse alpha (%) at fractions of each side's local half-width,
sampling every third priority-zero section, both sides with half-width
at least 5, first covering triangle per material, nearest DDS texel.

| Material | 0.65 | 0.85 | 1.00 | 1.20 |
| --- | --- | --- | --- | --- |
| Meadow | 96 | 63 | 31 | 2 |
| Steppe | 97 | 63 | 30 | 5 |
| Lake shore | 86 | 59 | 38 | 15 |

Rock had only eight edge hits. These samples exclude uncovered points
and do not measure final compositing. Stock riverbank diffuse reaches
near-full opacity around V=0.96, beyond the custom strip's 0.78 limit.
Do not transfer stock UV values directly between textures.

Next compare K alone with a shifted opacity peak at the waterline.
Then compare KA with KB at the same camera. Rill offsets use a half-sine
returning to 0.6 half-width at both ends. Oxbows can also produce isolated
arcs. Identify the layer before changing placement.

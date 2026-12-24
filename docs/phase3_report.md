# Phase 3 - Global 2D min/max hierarchy hybrid (COMPLETE: REJECT as default, opt-in extended-coverage mode)

## Design
- `shaders/pyramid_build.hlsl`: (min,max) buffer pyramid, ceil-divided levels (odd sizes), level 0 = depth.
- `shaders/far_trace.hlsl`: binary march, one point sample per major-axis pixel along the projected ray
  (device depth is affine there). Occluder interval `(s*(1-0.01), s*(1-0.002))`. Writes only 0,
  so near + far compose as `min()`. Far steps start at `near samples - 8` to overlap the near fade-out.
- A cell is skipped only if the ray's depth range over exactly the steps inside it cannot meet the
  occluder interval of any child. Iteration-limit exhaustion continues linearly, never "lit".
- The far method is unfiltered and hard-edged, unlike the near kernel.

## Correctness
- Pyramid vs exhaustive reduction: 80 cases incl. 1x5, 5x1, 1x16384 - 0 wrong cells.
- Hierarchical vs brute-force march: 264 pairs (reach 64-1024, odd sizes, held-out, azimuths) - 0 differing pixels.
- Leaf tests, reach 64: 1.41e9 -> 1.05e7 (plus 3.5e8 cell visits); reach 256: 4.91e9 -> 1.5e7 (plus 5.7e8 visits).

## Quality (geometric visibility; front-facing receivers, representable occluders)
| Mode | Held-out precision | Held-out recall | Held-out error rate |
| --- | --- | --- | --- |
| orig/128 | 0.712 | 0.508 | 0.0188 |
| orig/256 | 0.766 | 0.692 | 0.0140 |
| orig/32+hiz/256 | 0.780 | 0.810 | 0.0113 |
| orig/16+hiz/256 | 0.780 | 0.823 | 0.0110 |

9 split/reach combinations were screened; all are in `outputs/phase3/correctness/run*/summary.json`.
Occluders outside the depth input (`hidden_occluder`) remain unrecoverable.

## Cost (complete pass, ratio; 28 cases, A/A max 0.8%, no unstable cases)
| Mode | vs orig/256 | vs auto/256 | 4K median us |
| --- | --- | --- | --- |
| orig/256 | 1 | - | 1094 |
| auto/256 | 0.76 | 1 | 773 |
| orig/16+lin/256 | 2.87 | 3.79 | 3497 |
| orig/16+hiz/256 | 1.61 (worst 3.89) | 2.12 | 1539 |
| orig/32+hiz/256 | 1.43 (worst 3.44) | 1.89 | 1388 |
| orig/16+hizr/256 (pyramid reused) | 1.54 | 2.04 | 1499 |
| orig/16+hiz/128 | 1.30 | - | 1182 |

The pyramid itself is a small part of the cost (`hiz` vs `hizr`); the full-resolution march dominates.
No renderer-provided pyramid exists here, so `hizr` is hypothetical.

## Decision
Not accepted into the default chain: +43% to +89% time is far beyond the 10% quality-stage budget.
`orig/32+hiz/256` is Pareto-valid (better recall and error at higher cost) and is kept as an explicit,
opt-in extended-coverage mode. It requires a fixed 32-lane device.

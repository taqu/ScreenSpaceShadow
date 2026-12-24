# Phase 5 - Temporal stability (COMPLETE: REJECT)

## Method
`shaders/temporal.hlsl`: camera-transform reprojection, bilinear history with depth rejection
(2% relative device depth), optional 3x3 neighbourhood clamp, reset on first frame, camera cut and
light jumps. No motion vectors: moving objects rely on rejection/clamping. History: 2 x (visibility, depth),
16 bytes per pixel. Six scripted 24-frame motions (static, subpixel, pan, object, light, cut).

## Results (tuning: box, thin, dense; held-out: sparse, sky)
| Config | Stable residual reduction | Spatial error change | Max lag (frames) |
| --- | --- | --- | --- |
| reproj a=0.1 / 0.2 / 0.4 | 74 / 65 / 47% | +0.6 / +0.3 / +0.1% | 17 / 17 / 9 |
| clamp a=0.1 / 0.2 / 0.4 | 71 / 62 / 45% | -0.8 / -0.5 / -0.3% | 17 / 17 / 9 |
| held-out reproj a=0.1 | 85% | +5.4% | 9 |
| held-out clamp a=0.1 | 83% | +0.1% | 5 |

Resets reproduce the current-frame output exactly. Cost: 1.55x `orig/60` (worst 1.84x).

## Decision: REJECT
The lag gate (<= 2 frames) fails for every configuration and the cost exceeds the 10% budget.
Note on the metric: lag counts frames in which the current spatial mask already shows the new
visibility and the filtered output does not, followed along reprojected correspondences. The first
implementation counted any same-screen-pixel disagreement; it was replaced after review, i.e. after
results had been seen. The threshold was not changed. The gate uses the worst single pixel, which is
strict; a percentile-based lag policy would have to be set before a new experiment.

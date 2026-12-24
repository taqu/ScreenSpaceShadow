# Phase 4 - Adaptive thickness and bias (COMPLETE: new bias REJECTED; upstream edge option ACCEPTED as opt-in)

## Candidates (11 + constant baseline, 60 samples)
Receiver bias before the block test (constant, depth-step proportional, mixed; `ADAPT=1`), thickness
0.0025 / 0.01, and the upstream options `IgnoreEdgePixels` and `BilinearSamplingOffsetMode`.
Zero bias reproduces the unmodified kernel.

## Gate (frozen): >= 10% fewer false positives, <= 2% relative recall loss pooled and on box/thin/wall
| Candidate (tuning) | FP reduction | Recall loss | Protected loss | Result |
| --- | --- | --- | --- | --- |
| bias const 0.0005 / 0.001 / 0.002 | 5.2 / 5.6 / 7.3% | 0.2 / 0.9 / 2.2% | -0.2 / 0.4 / 2.1% | fail |
| bias slope 0.25-1 | <= 0.2% | 0.3-1.2% | <= 0.7% | fail |
| thickness 0.0025 | 22% | 48% | 61% | fail |
| thickness 0.01 | -8% | -17% (more recall) | -30% | fail (more acne) |
| IgnoreEdgePixels | **99.1%** | 1.1% | 1.94% | **pass** |

Held-out, IgnoreEdgePixels: FP 84,266 -> 2,417 (-97.1%), precision 0.573 -> 0.979, recall loss 1.07%,
protected loss 1.36%. Cost: 1.0004x (28 cases).

The first held-out evaluation omitted the protected-subset check; Codex review found this and it
was added before the decision. The tuning-set protected loss is close to the 2% limit.

## Decision
`orig/60+edges` (flags=2) is an opt-in quality preset. It changes shadow decisions and upstream warns
it can thin foliage edges, so it is not the default. Constant thickness/bias stays. The bias shader is
rejected; it is not on any accepted path. Block rejection under `IgnoreEdgePixels` stays exact
(covered by the flags cases) but its speed with this flag was not measured, so `auto+edges` is not validated.

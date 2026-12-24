# Phase 1 - Wave32 local 1D min/max (COMPLETE: ACCEPT via the `auto` selector)

## Predicate and bound
Upstream accumulators start at 1 and only take `min(acc, |start - d*scale| + fade)`, `fade >= 0`.
A sample with `|start - d*scale| >= 1` is neutral. `d` is the value upstream stores in
groupshared memory (bilinear/edge selection and perspective correction already applied), so
bounds are built over exactly what the predicate reads. For fixed `scale`, `d*scale` is monotonic,
so the block's `[min, max]` encloses every product. A block is rejected only if
`start - hi >= 1 + m` or `start - lo <= -(1 + m)`, `m = 4.8e-7 * (|start| + max(|lo|,|hi|))`,
which covers FMA differences. NaN samples are neutral in `min()`; NaN/inf bounds do not reject a finite sample.

## Implementation
`shaders/sss_minmax.hlsli`: aligned blocks of 4/8/16 over the unchanged shared array, built after
the upstream barrier, one extra barrier. Each lane walks its own samples in chunks of the block
size and tests the union of the (at most two) aligned blocks, so fade/hard indices stay
compile-time. Sample layout, fetches and accumulation are unchanged; group width stays 64 (two waves).

## Evidence
- CPU oracle (`selftest`): 4,000,000 adversarial trials, 182,781 rejections, 0 violations.
- GPU, 122 cases: 0 contributing samples in rejected chunks, 0 writer-record differences, 0 mask mismatches.
- Mutation test (threshold loosened to 0.9): detected by writer records, violation counter and mask check.

| Block | Lane-chunk rejection | Wave-unanimous rejection | Samples evaluated per writer-pixel (per lane) | Extra groupshared (60 samples) | DXIL lines (orig 727) |
| --- | --- | --- | --- | --- | --- |
| 4 | 70.0% | 59.0% | 19.5 | 256 B | 1266 |
| 8 | 65.1% | 55.1% | 22.9 | 128 B | 1052 |
| 16 | 55.7% | 47.1% | 29.3 | 64 B | 956 |

Base groupshared is 512 B. Counts are sums over all cases (all sample budgets).
"Per lane" is not what the hardware executes: a 32-lane wave skips a chunk only when every
lane does, so the wave-unanimous column is the closer proxy for saved work.

## Performance (RTX 4070 Ti SUPER, complete pass, ratio to `orig`; A/A geomean deviation <= 0.07%)
Screening (16 cases): mm4 1.40, mm8 1.02, mm16 0.87, mm32 0.86 (more per-case regressions).
Finalist `mm16`, full matrix (136 cases): geomean 0.9445, worst 1.103, 27 cases over the 5% limit.
By sample budget: 16: 1.02, 32: 1.06, 60: 1.02, 64: 1.06, **128: 0.85, 256: 0.75**.
On its own `mm16` therefore **fails** the gate.

## Selector
`auto` = `mm16` if the device is fixed Wave32 and samples >= 128, else `orig` (CPU PSO choice,
`resolveKernel()` in `src/main.cpp`). The threshold was derived from the matrix above and then
confirmed by two further full runs (`outputs/final/bench-full/run001`, `run002`):

| | geomean | stable-only | worst case | regressed > 5% | unstable cases |
| --- | --- | --- | --- | --- | --- |
| run001 | 0.9212 | 0.9195 | 1.018 | 0 | 3 |
| run002 | 0.9211 | 0.9195 | - | 0 | 3 |

Four held-out cases: geomean 0.918, worst 1.000.

## Decision: ACCEPT `auto`
The tool's verdict is `inconclusive` because 3 cases exceed the 5% run-spread limit. **The
acceptance is a judgement on top of that verdict:** the unstable cases are 60/64-sample cases where
`auto` and `orig` are the same shader (the A/A copy is equally unstable, and the set changes
between runs), so they cannot bear on the candidate. No threshold was changed. At equal reach
the mask is unchanged (writer-exact).

## Codex review
Two adversarial cycles (the per-phase limit). Cycle 1: weak min/max oracle, violations not failing
the run, unstable timings passing the gate - all fixed. Cycle 2: diagnostic kernels runnable with
undersized UAVs, load telemetry not matched to the adapter - both fixed and checked locally
(rejection tests), not re-reviewed.

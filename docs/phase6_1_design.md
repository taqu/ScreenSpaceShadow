# Phase 6.1 design (pre-implementation, for adversarial review)

Plan: `../RESEARCH_PLAN2.md`. Gates: `../configs/phase6_1/policy.json`. CPU model:
`../tools/benchmark/dispatch_model.py`.

## C. Root cause of the unwritten receivers
`BuildDispatchList` anchors quadrant bounds at `int(L + 0.5)` (round, truncating toward zero for
negative values); the shader anchors the ray lattice at `floor(L)`. When they disagree a bound is
one pixel short and, if it falls on a 64-pixel group boundary, an edge column gets no group. The
model reproduces the Phase 6 case exactly (13 pixels, 12 valid receivers, x = 959).
Replacing the CPU anchor with `floor(L)` is worse (more failing cases). Fix: keep the upstream
builder unmodified and pass padded render bounds `[-1, size + 1]` (new method IDs only). Stores
outside the texture are dropped by the texture UAV. Model sweep: upstream fails 9 of ~600
light/viewport cases, padding 1, 2 or 4 fails none.

## B. Atomic-free ownership (`owned`, `ownedmm16`)
Observed structure (model): every dispatched ray is a ring point P = (x, y) with Chebyshev radius
64k, no ring point is dispatched twice, a thread's pixel major coordinate is exactly
floor(L) +- (M - step), M = radius, step = thread_step in [0, 63]. x-major iff |x| > |y|.

    pixel(P, s) = floor(lerp(start, end, s / 64))     same formula as ComputeWavefrontExtents,
                                                      evaluated `precise` from integers and L
    q = pixel(P, s)
    own =
      prev = P - (0,1) if x-major else P - (1,0)
      not (prev has the same orientation and side, and pixel(prev, s) == q)
      and, for y-major threads only, with dx = q.x - floor(L.x) != 0:
          M' = 64 * ceil(|dx| / 64),  s' = M' - |dx|
          not (q.y within [pixel((+-M', -(M'-1)), s').y, pixel((+-M', M'-1), s').y])

Every quantity used by any thread's decision is the output of the one `pixel` function, so a
neighbour's position is bit-identical to what that neighbour computes itself; there are no
half-open windows on float values. The thread stores at q (not at the upstream `write_xy`), only if
`own`. All lanes still do all depth loads, groupshared writes and barriers. No buffer, no resolve.
Model sweep (450 cases, double precision): exactly one owner for every written pixel.

Canonical value: the winner is the first ray along the ring (x-major before y-major), NOT the
lowest writer slot used by `det` (slot order depends on dispatch enumeration and has no analytic
form). Changed pixels relative to `det` will be counted and reported.

Verification: diagnostic kernel records owned writers; require exactly one per valid receiver on
the GPU (float32), 10 bit-identical repeats, `ownedmm16` == `owned`, a negative control with the
seam test removed must be detected.

## D. Disjoint near/far split (s = 32 samples)
Near: unmodified upstream response with SAMPLE_COUNT = 32, samples at major-axis offsets 1..32 on
the interpolated shared ray (4 hard samples, 4-bucket average, fade on the last 8).
Far: hard binary march over steps [33, N] from the receiver texel centre. Composite =
min(near, far-binary): the far result is 0 only for an occluder at k >= 33, so a near-only occluder
keeps the upstream soft response unchanged. No interval is evaluated twice; no `edges` in the
protected near path (an edges variant is reported separately).
Known consequences to measure: (a) the near kernel fades samples 25..32 whereas upstream with N
samples does not, so a weak hit there is weaker than in `orig/N`; (b) a thin blocker at k = 33 is
hard while at k = 32 it is a 1-of-4-bucket soft response: a step in the response at s;
(c) the two paths sample different rays and footprints, so the boundary is exact in step index,
not in geometry. Evaluation: per-pixel-distance response profiles (mean visibility and recall by
reference occluder distance, 1 px bins) against an independent CPU composite.

## E. Far cost
Controls: `lin` vs `hiz`; `skip0` for `owned` reads the R8_UNORM mask through a typed UAV load
(capability checked); half-res far (nearest valid representative, full-res fallback by depth tau,
skip only if all block members are saturated) writing 0 into the mask, no owner buffer. No tile
classification is planned: a tile's depth range does not prove that rays leaving it hit nothing,
and `skip0` measured only 1.4 %.

## Revision 1 (after Codex adversarial review; verdict was needs-attention, 3 high findings)
1. **Float32 lattice.** Accepted. The major pixel coordinate is now computed in integers,
   floor(L) +- (M - s); only the minor coordinate is floating point (`precise`). The owned modes
   declare a supported range |L.x|, |L.y| <= 2^20 pixels; outside it the host selects `det` and
   prints a diagnostic. Minor-coordinate contiguity is not assumed proven: the GPU writer map
   (including extreme in-range lights, both signs of W, ring ends) is the gate.
2. **Projected-light pixel.** Its ray has zero screen length, so no screen-space sample exists and
   the value is neutral (1, the clear value) by definition, for either sign of W. It is counted and
   reported separately, never silently masked. The CPU march oracle must agree it is lit. Final
   stores get an explicit bounds check.
3. **Split footprint.** Accepted; an exact geometric hand-over is not claimed. Contract: near owns
   projected major-axis distance (0, 32] with the upstream footprint; far owns [33 - b, N] from the
   receiver texel centre, b = declared dual-evaluation band, tested at b = 0 and b = 2. The composite
   is approximate at the seam and is judged by directed one-texel blocker sweeps across s against
   geometry rays, both signs of W, with per-distance traces (policy gates unchanged).

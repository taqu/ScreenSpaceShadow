# Phase 6 algorithm design (pre-implementation, for adversarial review)

Plan: `../RESEARCH_PLAN.md` (the plan file lives at the repository root, not in `docs/`).
Frozen gates: `../configs/phase6/policy.json`. Nothing in this document is implemented yet.

Context: D3D12, SM 6.6, Wave32 (RTX 4060 Ti; Phases 0-5 were measured on a 4070 Ti SUPER, so all
timing is re-measured). Depth is finite reversed-Z (near 1, far/clear 0). Mask: 1 = lit.

## D1. Deterministic near pass (`det`), revision 2

The analytic half-open ownership rule of revision 1 is withdrawn: review showed that per-thread
`lerp` rounding can yield two or zero accepted writers. Ownership is now defined over the stores
that actually happen:

    owner = R32_UINT buffer, one uint per pixel, cleared to 0xFFFFFFFF
    InterlockedMin(owner[p], (writerSlot << 8) | round(result * 255))

`writerSlot` (dispatch base + group + thread) is unique per thread, so the lowest slot always wins
and the value bits never decide. The darkest value is not preferred. The set of stores equals that
of `orig`, so coverage cannot change. Slot < 2^24 is checked on the CPU (the mode is refused
otherwise). A resolve pass after a UAV barrier writes the mask; unclaimed pixels keep the lit clear
value. Cost: one atomic per thread, one resolve pass, 4 bytes/pixel; all included in timing.
All 64 lanes still execute every groupshared write and barrier.

## D2. Far pass: exact work removal

The near pass writes mask values in [0,1]; the far pass (`far_trace.hlsl`) only ever writes 0.0.
Therefore, if the near result at a pixel is exactly 0, the far result cannot change the output.
Rule `skip0`: after the UAV barrier, load the near result at each final receiver and return if it
equals 0 (for D3 a block is skipped only if every valid member is 0).
Requires R8_UNORM typed UAV load support (checked at start-up; otherwise the mode is refused).
This is exact only when the near mask is deterministic; with upstream multiple writers the skip
decision follows whatever value is in the mask, and the output still equals the no-skip output for
that same near mask. It is verified by comparing `skip0` on/off over one identical near mask.

## D3. Far pass: half-resolution evaluation (approximate)

Dispatch the far march over ceil(w/2) x ceil(h/2). The representative receiver of each 2x2 block is
a real full-resolution texel (never an averaged depth), chosen as the nearest (maximum
reversed-Z) valid texel. It is marched with the same full-resolution ray and leaf predicate as the
full-resolution far pass. A full-resolution composite then assigns each pixel q of the block:
- if |d_q - d_rep| <= tau * max(d_q, d_rep): take the block result;
- else march q itself at full resolution (explicit fallback at discontinuities and thin features).
Background (d = 0) is skipped. Odd edge blocks are bounds-checked; depth ties pick the lowest
(y, x). Equal depth does not imply equal visibility (adjacent rays can hit a one-texel blocker or
leave the screen differently), so the sharing is lossy by construction and is gated on the
geometry reference including thin-feature families. tau is screened in {0.005, 0.02}. Variant without fallback is also
measured. This is labelled approximate: it is compared against the full-resolution exhaustive far
pass and against the geometry reference.

## D4. Conservative hierarchical traversal (existing, re-audited)

Leaf hit: s*(1 - T) < z_ray < s*(1 - B), with T = thickness, B = bias, s = texel device depth.
For a cell with texel min/max (lo, hi) and the ray depth interval [a, b] over the steps inside the
cell (depth is linear in the step), the cell is skipped iff  a >= hi*(1 - B)  or  b <= lo*(1 - T).
Both factors are positive for 0 <= B <= T < 1, so every contained s gives no hit. Both pyramid
channels are required. Steps inside a cell are found by `CellExit` (verified by texel
monotonicity). Iteration cap 192 falls back to a linear march. Levels use ceil-divided sizes so
odd edges are covered. Rays stop at the screen edge, at device depth outside [0,1], and before the
light vanishing point when w > 0 (light in front of the camera); for w <= 0 (behind the camera)
the ray runs away from the projected point.

## E. Quality composition

Equal requested reach N >= 64: near = Bend kernel with n samples, far = steps [n - 8, N], composed
as min(near, far-binary). The intervals intentionally overlap and are NOT the disjoint split of the
plan's E1: Bend samples an interpolated shared ray with a two-texel footprint while the far march
samples single texels from the receiver centre, so no exact boundary attribution exists. Consequences
that must be measured: thin blockers straddling n (split sweep), hardening of the near fade-out,
behaviour for w > 0, w = 0 and w < 0. Budget: complete GPU time of `orig` at N on the same case.

## Verification (revision 2)

- D2: compare skip on/off over one identical near result (`det`), bit for bit.
- D4: hierarchy against linear march (existing) AND an independent double-precision CPU march that
  checks the shared ray setup, endpoints and leaf decisions; differences are reported per cause.
- D3: judged only on the geometry reference and the budget.

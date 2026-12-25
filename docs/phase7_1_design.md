# Phase 7.1 design (pre-implementation)

Plan: `../RESEARCH_PLAN4.md`. Frozen reference: rc.1 (`../outputs/phase7_1/reference/frozen.json`).
Product source stays one file, `../shaders/ScreenSpaceShadows.hlsl`. The supplied Godot GLSL the plan
mentions is not in the repository; nothing is borrowed from it.

## B. Parallel rays
Light in clip space L = (X, Y, Z, W) = (direction, 0) * viewProjection. Projected light pixel is
L.xy/W; it is at infinity iff W == 0. Upstream clamps |W| to 1.28e-4, i.e. a finite light millions of
pixels away, where float32 pixel positions have ~0.5 px resolution, and it drops Z (correct for a
perspective matrix, where Z = -bW = 0; wrong for other projections such as orthographic).

For W == 0 a receiver at pixel p, depth d0, moving towards the light by t (clip units / w_p) moves by
(X*width/2, -Y*height/2) t pixels and Z t in depth. So per pixel of the major axis towards the light:
slope m = v_minor / v_major, depth step g = Z / |v_major|, both independent of the receiver.

Lattice (integer): m in 16.16 fixed point M. For major pixel a: off(a) = M*a + 32768,
minor pixel = c + (off(a) >> 16), bilinear weight = frac(off(a)) - 0.5. c is the ray index.
Group = (segment j of 64 major pixels, ray row y). c = y - max(off(64j)>>16, off(64j+63)>>16).
Thread t: major a = 64j + t if the light is towards +a, else 64j + 63 - t; sample n = t + 64 i is at
a + dir*64i. Dispatch: ceil(major/64) x (minor + ceil(63|m|) + 2). Writes outside the texture are
skipped. |M| <= 65536 and |a| <= 16768 keep int32 exact.

Ownership: for fixed a, (y -> minor pixel) is y - const, so no two threads write one pixel; every
on-screen pixel has j = a/64, t from a, y = b - (off(a)>>16) + max in range. No atomics, no Int64.

Predicate: the match condition d_n = d0 + g (n - t) rearranges to (d_n - g n) = (d0 - g t).
stored[n] = shadowDepth[n] - g n, start = sampleDepth0 - g t, scale = 1 / (thickness * |far - d0|)
(the limit of upstream's min(s+dir, 1/thickness) * s / |far-d0| applied to (d - Lz)/s).
start*scale - z_sign, hard/soft/fade, contrast and the min/max block rejection are unchanged; the
rejection proof only needs every candidate to be |start - stored*scale| + fade with fade >= 0.
Unlike the finite path all of a receiver's samples lie on its own ray, so a per-pixel scalar
reference is exact (up to float/double rounding).

Host: `buildParallelDispatch` accepts only W == 0 exactly; same 14-dword constants reinterpreted:
lightCoordinate = (M as int bits, g, dir, xMajor), waveOffset = render size. X = Y = 0: no screen ray,
error (caller treats as lit). No near-parallel approximation: not implemented.
Permutation `SSS_PARALLEL=1` (with or without min/max). The finite kernels are unchanged.

## C. Ownership for finite rays (`SSS_OWNED=1`, research-grade until qualified)
Phase 6.1 defect: the value was computed at the float ray position but stored at the integer-exact
owner pixel. Change: the thread's ray position is derived from the same exact geometry
(major = m + 0.5, minor = q + clamped fraction, floor(minor) == q), so the stored value is the value
of the stored receiver. Requires padded bounds [-1, size+1], |light| <= 2^20 px, Wave32 and Int64;
otherwise an explicit error. Parallel permutations are owned by construction and need none of this.

## D. Sample counts
Highest groupshared index read is (63 + 1) + (N - 1) = N + 63, so READ_COUNT = ceil(N/64) + 1
suffices. Upstream N/64 + 2 allocates one unused block when 64 divides N. Candidate: tight
READ_COUNT for 128/256 (identical output expected) versus actual 127/255 (which have the same
READ_COUNT as tight 128/256). 63 versus 60 is a reach change only.

## E. Jitter (`SSS_ENABLE_JITTER=1`, default off)
start = start + (hash(pixel, frameIndex) - 0.5) * strength, in units of the thickness window, after
`start*scale - z_sign`. Own integer hash. Two extra constants only in these permutations. The same
per-thread `start` feeds the rejection test, so min/max stays conservative. No history.

## Verification
* Parallel: independent Python double reference per pixel (small images), writer-count test wrapper
  (`SSS_STORE` hook, test-only), min/max == original, 10 repeats bit-identical.
* Owned: writer count 1, receiver identity (floor of the sampled position == stored pixel), scalar
  reference, 10 repeats, negative control, edge-hole case.
* Jitter: disabled permutation DXIL identical; enabled min/max == enabled original.

## Revision 1 (Codex adversarial review: needs-attention, 2 high, 2 medium)
1. Lattice footprint: accepted as a documentation and test gap. The parallel path keeps upstream's
   semantics (a shared ray per texel row, receiver depth at the texel centre, minor-axis phase used
   only for filtering). Two references: the exact lattice oracle (correctness) and an unquantised
   receiver-centre ray (quality difference, reported, not a pass/fail equality).
2. Border/sky samples: accepted. A sample whose primary depth equals the far value is stored as the
   neutral value 1e10 in the parallel path; a far receiver is lit. Same rule in the oracle.
3. Owned receiver rounding: accepted. The integer owner pixel is used for the primary fetch and the
   store; the fraction is carried separately. The test hook reports the fetched and stored texels.
4. READ_COUNT saving: not accepted, the finding's arithmetic is wrong. Upstream N/64+2 is 4 at 128
   and 6 at 256.

| N | upstream READ_COUNT | ceil(N/64)+1 | highest depth index N+63 | allocated (tight) | highest min/max block |
| --- | --- | --- | --- | --- | --- |
| 60 | 2 | 2 | 123 | 128 | - |
| 63 | 2 | 2 | 126 | 128 | - |
| 127 | 3 | 3 | 190 | 192 | 11 of 12 |
| 128 | 4 | 3 | 191 | 192 | 11 of 12 |
| 255 | 5 | 5 | 318 | 320 | 19 of 20 |
| 256 | 6 | 5 | 319 | 320 | 19 of 20 |

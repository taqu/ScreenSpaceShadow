# Phase 6 report - quality-oriented extended screen space shadows

## 1. Outcome
**No new quality mode is adopted. Production selection is unchanged**: `auto` (`mm16` when samples
>= 128 on fixed Wave32, otherwise upstream `orig`). The best candidate improves quality clearly on
held-out data but costs 1.77x (N=256) and 2.73x (N=128) of `orig`, outside both the default (1.00x)
and premium (1.25x) budgets. It stays selectable as **research-only**.

| Mode | N < 64 | N >= 64, fixed Wave32 | Other devices |
| --- | --- | --- | --- |
| Original | upstream | upstream | upstream |
| Fast / default (`auto`) | upstream | `mm16` if N >= 128, else upstream | upstream |
| Quality default | same as Fast | same as Fast (no candidate passed) | upstream |
| Research only (`det/32+hiz/N+skip0+edges+from4`) | not offered | explicit opt-in | refused |

Work status: A, C, D, F, G COMPLETE with the gaps in section 9; B PARTIAL (coverage gate fails);
E COMPLETE (both finalists rejected for production).

## 2. Controls, environment, deviations
- RTX 4060 Ti, driver 32.0.16.1088, Wave32; Intel UHD 770, driver 32.0.101.7088, Wave16. Windows 11,
  SM 6.6, DXC from Vulkan SDK 1.4.363.0, MSVC `/W4 /WX`, DXC `-WX`. Upstream provenance and licence:
  `third_party/bend_sss/`. PIX and hardware counters: unavailable.
- Phases 0-5 were measured on an RTX 4070 Ti SUPER; all timings here are new.
- Phase 0-5 regression passed before any change and again from an empty build directory with the
  Phase 6 kernels, and once more after the review fixes and LF normalisation (`test.ps1`, exit 0).
- `orig`, `mm*`, `ref32` and other near kernels are byte-identical to the pre-change build (165
  compared; only far-pass and pyramid kernels changed).
- Prior opt-ins: old-corpus recall 0.810 (`orig/32+hiz/256`) vs 0.692 (`orig/256`) reproduced;
  time 1.39x; `edges` 1.001x.
- Intel: `det` modes are refused with a diagnostic; `auto`/`orig` run. 122 cases, no coverage
  failures, 0.41 % of pixels differ from NVIDIA. 1080p about 2.0 ms (60) and 6.6-7.1 ms (256).
- Timing boundary: mask clear, all shadow passes, resolve/composite, HZ build and barriers. Native
  timestamps, 100 warm-ups, 200 iterations x 5 runs (some tuning screens: 100 x 3), interleaved,
  with A/A control. Back-to-back hot cache only.
- **The GPU was shared with desktop applications (about 5-35 % load). Many runs exceed the 15 % idle
  limit or have noisy cases, so no Phase 6 timing is a validated speed result.** Budget failures are
  far larger than the observed A/A deviation (<= 0.13 %).

## 3. Write ownership (package B)
- Upstream, over 66 case-runs: 1,694,511 multiply written pixels, 108,571 with differing values,
  76,040 differing in lit/shadowed. Up to 10,393 pixels change between identical runs.
- `det`: `InterlockedMin(slot << 8 | value8)` plus a resolve. 0 changed pixels between repeats,
  equals the lowest-slot writer everywhere, `detmm16` bit-identical (with and without `edges`;
  also at 96, 128, 192 samples).
- **B3 FAILS.** With the light off-screen (960x540, light (0.6,0.6,0.5), default camera) upstream
  never writes 12 valid receivers in column x=959 (rows 105-489). `det` keeps the same store set and
  inherits the hole. `phase6.py correctness` records `writers_zero` but does not fail on it.
- Cost of determinism: `det` is 1.18x (N=256) and 1.34x (N=128) on held-out, and 2.5x / 3.8x at 4K
  in the resolution matrix. Cause not established (no counters).

## 4. References and data (package C)
- R1: exhaustive Bend predicate (writer records); linear far march for HiZ/skip; independent CPU
  march: 18 of 20,974,296 pixels differ in double precision, 1 in float32 (unexplained).
- R2: CPU geometry ray reference; cylinder intersection checked against marching (1137 hits, 0
  mismatches). Regions as in `configs/phase6/policy.json`.
- Tuning 16, held-out 24, final regression 16 cases over 8 new families, frozen before candidates.
- A depth-edge mask bug found in review was fixed and held-out/final quality re-measured. It changes
  only the `depth_edge`/`flat` numbers; the finalists were not changed.

## 5. Threshold (package D1)
Time `mm16` / `orig` (tuning, 16 cases): 64: 1.060; 96: 0.926; 128: 0.889; 192: 0.830; 256: 0.798.
Held-out (24): 96: 0.954 (worst 1.049), 128: 0.917 (worst 1.018). 96 misses the 5 % target on
confirmation, so **the threshold stays 128**. Resolution matrix: 0.874 at 128, 0.767 at 256.

`edges` alone (D2): held-out FPR 0.0199 -> 0.0015 and precision 0.81 -> 0.95 at N=256, but recall
-2.2 pt and contact/thin recall down to -7 / -10 pt in some families. Fails the protected gate;
stays an explicit opt-in.

## 6. Candidates (packages E, F)
| Candidate | Hypothesis | Result | Decision |
| --- | --- | --- | --- |
| `det/32|64+hiz/N` | far march adds recall | recall up, precision -2.4 pt | REJECT without `edges` |
| `+edges` (far from n-8) | `edges` removes false shadow | thin -2.1 pt (pipes) | REJECT |
| `+from4/8/16` | earlier far start restores thin casters | passes all families on tuning | finalist |
| far-only `none+hiz/N` | near pass is redundant | 1.59x (256), thin -16 pt | REJECT |
| half-res far, no fallback | cheaper | worse than fallback | REJECT |
| half-res `tau` 0.02 (vs 0.005) | fewer fallbacks | no gain | REJECT |
| far thickness 0.005 (vs 0.01) | match near thickness | recall gain only +1.5 pt | REJECT |
| `skip0` | exact work removal | 0 changed pixels, -1.4 % time | kept inside research mode |
| `lin` instead of `hiz` | cost control | 2.39x vs 1.60x at 256 | REJECT |
| HiZ max level 1-10 | exact cost knob | 6 is about best | unchanged |
| finalist **half** `+half+edges+from8` | cheaper quality | thin -1.3 pt held-out, 1.31x / 2.08x | REJECT |
| finalist **full** `+skip0+edges+from4` | quality | all quality gates pass, 1.77x / 2.73x | RESEARCH ONLY |

## 7. Held-out and final-regression results
Macro averages; time is the geometric mean of complete-pass ratios to `orig/N` (held-out).

| Set, N | Mode | Recall | Precision | FPR | Contact | Thin | Time |
| --- | --- | --- | --- | --- | --- | --- | --- |
| held 256 | orig | 0.599 | 0.810 | 0.0199 | 0.734 | 0.557 | 1.00 |
| held 256 | auto | = orig mask | | | | | 0.83 |
| held 256 | orig+edges | 0.577 | 0.946 | 0.0015 | 0.712 | 0.527 | ~1.00 |
| held 256 | det | 0.598 | 0.810 | 0.0198 | 0.734 | 0.556 | 1.18 |
| held 256 | half | 0.722 | 0.873 | 0.0050 | 0.849 | 0.690 | 1.31 |
| held 256 | full | 0.746 | 0.894 | 0.0042 | 0.873 | 0.725 | 1.77 |
| held 128 | orig | 0.433 | 0.748 | 0.0191 | 0.730 | 0.421 | 1.00 |
| held 128 | half | 0.544 | 0.868 | 0.0033 | 0.847 | 0.546 | 2.08 |
| held 128 | full | 0.563 | 0.889 | 0.0027 | 0.871 | 0.572 | 2.73 |
| final 256 | orig | 0.629 | 0.839 | 0.0106 | 0.741 | 0.577 | - |
| final 256 | full | 0.685 | 0.875 | 0.0048 | 0.817 | 0.623 | - |
| final 128 | orig | 0.436 | 0.794 | 0.0091 | 0.733 | 0.378 | - |
| final 128 | full | 0.480 | 0.880 | 0.0021 | 0.810 | 0.411 | - |

Paired recall gain of `full`, 95 % CI by family bootstrap: held 256 +14.8 [7.9, 23.2], held 128
+13.0 [7.2, 20.9], final 256 +5.6 [3.0, 8.4], final 128 +4.4 [2.7, 6.4] points. The held-out gain
is much larger than the final-set gain. Raw TP/FP/FN/TN are in `outputs/phase6/quality/run019-022`.

**Gates (full):** recall >= +3 pt PASS; cross-axis PASS; protected families PASS; flat false shadow
PASS; default budget FAIL; premium budget FAIL; B3 coverage FAIL (inherited). Other resolutions cost
more: matrix 2.35x (256) and 3.65x (128) geometric mean.

**Equal budget, not equal reach:** more upstream samples buy recall more cheaply. Held-out `orig/256`
(340 us) has recall 0.599, precision 0.810; `full/128` (481 us) has 0.563, 0.889. The candidate's
advantage at equal cost is precision, not recall.

Motion sequences (3 scenes, 24 frames): stable-pixel residual for camera pan 0.0038 (`orig`),
0.0019 (half), 0.0012 (full); light motion 0.0057 / 0.0024 / 0.0022. No new flicker was measured.

## 8. Memory
`det`: 4 bytes/pixel owner buffer (+1 for half-res storage), allocated only when used. HiZ: two
floats per cell over all levels, about 2.7 bytes/pixel. No history buffers. CPU dispatch list < 1 us.

## 9. Gaps and limits
- No directed sweep of blockers across the near/far split; near/far overlap instead of the plan's
  disjoint intervals. With `from4` the hard far result covers almost the whole near range, so soft
  fade near contacts is likely hardened; the hard-visibility reference cannot measure that.
- Only one scene's error maps were inspected visually (held-out fence): less horizon banding,
  slightly more over-shadow along rails. More images are in `outputs/phase6/final/run001`.
- Screening used about 39 variant-by-reach combinations (17 distinct pipelines). Under the stricter
  reading the cap of 36 was exceeded without prior declaration.
- Not done: frame-like cache control timing, 1440p/4K quality, real game captures, AMD, odd counts
  such as 63 (no kernel).
- The candidate relies on `edges`, which accounts for most of the FPR improvement.

## 10. Suggested next steps (not started)
Cheaper deterministic near output (the 4K cost); upstream right-edge coverage fix as a new method
ID; far-pass tile culling; a lower-cost traversal at short reach, where HiZ barely beats linear.

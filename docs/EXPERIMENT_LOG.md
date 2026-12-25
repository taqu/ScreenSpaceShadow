# Experiment log - Phase 6

## E000 - Setup and deviations (2026-12-25)

- Plan file: `RESEARCH_PLAN.md` at the repository root (CLAUDE.md names `docs/RESEARCH_PLAN.md`,
  which does not exist). Not moved or edited.
- CLAUDE.md says "from Phase 1 onward"; the plan states Phases 0-5 are complete and defines Phase 6.
  Work packages A-G are executed in order. No milestone is changed.
- Primary GPU: RTX 4060 Ti, driver 32.0.16.1088, fixed 32 lanes. Phases 0-5 used an RTX 4070 Ti
  SUPER, so no earlier timing or threshold is carried over as a budget.
- DXC from Vulkan SDK 1.4.363.0 (earlier reports: 1.4.313).
- Git write commands are not permitted in this environment: nothing is committed.
- Codex: `/codex:review` and `/codex:adversarial-review` are `disable-model-invocation` commands, so
  the underlying `codex-companion.mjs` script is run directly, as authorised by CLAUDE.md and the
  user's request.
- Gates frozen before any candidate: `configs/phase6/policy.json` and the tuning (16), held-out (24)
  and final-regression (16) manifests.

## E001 - Build and CPU oracle

- Clean build, `/W4 /WX`, DXC `-WX`: 167/167 targets.
- `sss_harness selftest`: 4,000,000 trials, 182,781 rejects, 0 violations.

## E002 - Codex adversarial review of the design (before implementation)

Command: `codex-companion.mjs adversarial-review --wait` (focus: ownership, skip0, half-res, HiZ,
register/LDS). Verdict: needs-attention.

| Finding | Disposition |
| --- | --- |
| High: D1 half-open rule can give 0 or 2 writers at float ties | Accepted. Rule withdrawn; replaced by InterlockedMin on a unique writer slot (design D1 rev 2) |
| High: D3 depth fallback misses thin occluders on flat receivers; skip0 per representative is wrong | Accepted. D3 declared lossy and gated on the geometry reference; block skip only if all members are 0 |
| High: near/far have no shared footprint or boundary | Accepted as a limitation. Overlap declared as a deviation from plan E1; split sweeps required |
| Medium: linear/HiZ parity can share projection or leaf errors | Accepted. Independent CPU march oracle added; w < 0 and w = 0 treated separately |
| Note: measure registers, spills, occupancy, LDS conflicts | Not measurable here (no PIX or counters); reported as unavailable |

## E003 - Baseline on RTX 4060 Ti
`test.ps1` before changes: exit 0. Upstream repeat differences up to 10,393 pixels.

## E004 - `det`, `skip0`, half-res kernels
First correctness run: 6 failures, each 1 pixel, traced to double vs float32 rounding in the checker.
After the fix 0 failures. March oracle: 18 (double) / 1 (float32) of 20,974,296 pixels.

## E005 - Quality screening (tuning; macro recall / precision, N=256)
orig .564/.819; det/32+hiz+skip0 .667/.795; +edges .661/.869 (thin -2.1 pt pipes);
+edges far_first=16 .672/.867, 8 .696/.864, 4 .718/.862; half+edges+from8 .664/.837;
none+hiz from1 .712/.819 (thin -15.8 pt). Thickness 0.005: .579/.841. tau 0.02: .617/.781.
Finalists frozen in `configs/phase6/finalists.json` before held-out.

## E006 - Timing, threshold, held-out
See `phase6_report.md` sections 5-7. Finalists fail the budget; threshold stays 128.

## E007 - Codex code review (`review --wait`, run as a background task)
| Finding | Disposition |
| --- | --- |
| P2 contaminated benchmarks not marked | Fixed (`contaminated`, `validated`); earlier summaries lack the fields, their load values are recorded |
| P2 depth-edge mask one-sided | Fixed; held-out and final quality re-measured |
| P2 owner buffer allocated for all variants | Fixed (lazy) |
| P3 `+half+skip0` silently aliases `+half` | Fixed (rejected) |
The review command takes no focus text, so the CLAUDE.md focus items were covered only by the earlier
adversarial review; register pressure, occupancy and LDS conflicts remain unmeasured. No
`/codex:rescue` was needed (no problem survived two fix attempts). The fixes were not re-reviewed.

## E008 - Coverage hole and decision
12 valid receivers in the last column are never written by upstream for an off-screen corner light;
B3 fails. Production selection unchanged.

## Phase 6.1 (plan: `RESEARCH_PLAN2.md` at the repository root; CLAUDE.md says `docs/`, which does not exist)
Frozen before candidates: `configs/phase6_1/` (policy + 16 tuning / 24 held-out / 16 final cases),
`outputs/phase6_1/frozen_hashes.json`. The plan reuses no Phase 6 set as confirmation data.

### P61-E000 controls, quiet GPU (run026-run028 under outputs/phase6/benchmarks, load 0-3 %)
Matrix geomean vs orig: auto 0.877 (128) / 0.769 (256); det 1.68 / 1.38 / 2.29 (N=60); detmm16 1.56 /
1.15; det+hiz+skip0+edges+from4 3.63 / 2.26. Higher than Phase 6's contended measurements.
Cases flagged noisy at 128 and 60; 256 validated.

### P61-E001 design review (Codex adversarial, before implementation): needs-attention, 3 high
Float32 lattice, projected-light pixel, split footprint. See docs/phase6_1_design.md revision 1.

### P61-E002 C: coverage root cause
Upstream CPU rounds the light position, the shader floors it: a quadrant bound is one pixel short and
edge columns get no group. Fix in new method IDs only: render bounds padded to [-1, size+1].

### P61-E003..E006 B: atomic-free ownership (`owned`, `ownedmm16`)
- E003 float ownership with `precise`: stored values shifted by one receiver (precise propagated into
  upstream arithmetic; scalar reference confirmed upstream value correct). REJECT.
- E004 float without `precise`: 195,960 unwritten receivers (far-off lights). REJECT.
- E005 exact integer geometry, light snapped to 1/1024 px, int64 multiply, no divide: 57 cases x
  {60,64,128,256}: 0 unwritten, 0 conflicting stores, 10 bit-identical repeats, ownedmm16 == owned,
  negative control detected, 12-receiver upstream defect repaired (scalar reference <= 1.5 LSB).
  Semantic differences: 0.027 % of pixels hold the identical value of a neighbouring ray's receiver
  (rounding); 0.24 % differ from `det` by > 1 LSB (first ray along the ring wins, not lowest slot).
  My initial test demanded exact upstream values; it was changed to "identical value of an adjacent
  writer" (disclosed here; the frozen policy gates were not changed).
- Range: |projected light| > 2^20 px falls back to det with a diagnostic. Requires Int64ShaderOps.
- D composite check: owned/32+lin/256+from33 == min(near, far) computed on the CPU; hiz == lin.

### P61-E007 int64 fast path (B config 3 of 6 counting the two rejected float forms as 2)
Float estimate, integer settlement only within 1e-3 of an integer. Full suite: 0 failures (coverage/run006).
Matrix (quiet, run033-035): owned/det at 4K 0.18 (60), 0.28 (128), 0.43 (256); owned/orig 1.16-1.23
(60), 1.00-1.07 (128), 0.99-1.06 (256). 9.2 deterministic-only gate (>= 20 % 4K, no 1080p regression)
PASS; the separate 5 % target vs orig is missed at N=60 and narrowly at 1080p.

### P61-E008 D: disjoint split (split/run003, quality/run024)
`from4` gains come from resampling the protected near region (recall 0.75-0.78 vs 0.59 below 22 px).
Disjoint b=0 has a recall dip to 0.33 at 27-28 px (near fade) and a visibility jump ~0.47 -> 0.19;
b=2 and b=8 move, not remove, the step: a soft near response cannot join a binary far response within
2 LSB. Near-only receivers are exactly preserved (composite check). Split jump gate: FAIL (all b).
D configs used: from33, from31, from25, edges+from25 (4/4).

### P61-E009 E3 / held-out (quality/run025, run026)
far_tau 0.002 (approximate half) recovers most of the half-res loss. Held-out recall / precision:
orig 0.637/0.832, full from4+edges 0.781/0.905, half+edges+from8 0.755/0.885, same tau2 0.774/0.904,
split from33 0.725/0.818, from25 0.738/0.817, edges+from25 0.735/0.912.

### P61-E010 Phase 6 float32 march mismatch resolved
fence/onscreen, far-only reach 256, pixel (825,508): at step 230 the ray is at x = 687.00006, one
float32 ulp (6.1e-5) from a texel edge, the only step within 0.002 px of an edge. GPU division is not
required to be correctly rounded, so GPU and CPU may floor to different texels. A tie, not a
traversal defect (HiZ == linear on the GPU remains exact).

### P61-E011 Codex code review (4 findings, all fixed)
Owned normal output now clears to 1 (projected-light pixel neutral; tests use sentinel=1), exact
reference cache key, bench_table tolerates missing resolutions, Int64 check covers recown kernels.
After fixes: clean-build test.ps1 exit 0 (outputs/phase6_1/final_test.log, coverage/run007).

### P61-E012 E timing (quiet, run040/run041), complete pass vs orig at equal reach
256: owned 1.02, split+lin 2.78, split+hiz 1.56 (from33) 1.62 (from25), half+edges 1.82, half tau2 2.26,
full from4 2.25. 128: owned 1.04, split+hiz 2.21-2.33, half 3.10, full 3.62. Nothing reaches the 1.25x
premium. Equal time: split/128 (547 us at 1080p) costs more than orig/256 (440 us) and has lower
recall (0.529 vs 0.637, quality/run027). Two runs of this matrix (run036/run037) ended empty; the
logged rerun succeeded; cause unknown.

### P61-E013 Intel UHD 770
orig and auto run; owned, ownedmm16, det refused with a diagnostic.

### P61-E014 final corpus, 4K, motion, stage attribution; phase closed
quality/run028 (final), run029 (4K), run031 (motion), benchmarks/run042. At 4K no extended mode gains
3 pt recall and each loses contact or thin recall in some family: all extended candidates REJECT.
D screening used 7 variant-by-reach configurations against a budget of 4 (deviation). Production
selection unchanged; `owned`/`ownedmm16` added as opt-in. Full statement: docs/phase6_1_report.md.

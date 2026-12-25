# Experiment log: Phase 7 (plan: RESEARCH_PLAN3.md, repository root)

GPU: RTX 4060 Ti (driver 32.0.16.1088), Intel UHD 770. DXC 1.9.0.5512. Policy `configs/phase7/policy.json`.

## P7-E000 freeze (A)
Source and shader hashes: `outputs/phase7/pre_consolidation.json` (no source differs from the Phase 6.1
final hashes). `test.ps1` before any change: exit 0 (`outputs/phase7/baseline_test.log`).

## P7-E001 ownership excluded (plan 8.3)
`owned` assigns 0.027 % of pixels the value of an adjacent receiver. No resolution and no predeclared
error policy exist, and one GPU was validated. Research only. Consequences: upstream dispatch bounds,
no Int64 in the product; the coverage hole and overlapping writers stay as documented limitations.

## P7-E002 design review (Codex adversarial): needs-attention, 1 high, 3 medium. All addressed
1. Fallback without availability gate: terminal `UnsupportedDevice` / `PipelineCreationFailed`; both PSO
   failure branches at 128 and 256 are tested.
2. Legal short counts without binaries: the failure message names the packaged counts and the define.
3. ABI not specified: `release/docs/shader_configuration.md`; `static_assert` size; the example runs both
   paths through the standalone root signature.
4. Coverage exception without pixel gate: `phase7.py` requires the unwritten set to equal the pixels
   with no upstream writer, identical across paths.

## P7-E003 consolidation (B)
Hypothesis: one file reproduces both kernels exactly. Isolated compile (only the .hlsl present):
* cs_6_6: DXIL instructions equal `orig_s*` / `mm16_s*` except one resource-properties annotation
  (constant buffer 88 -> 56 bytes).
* cs_6_0: original path equals the upstream header at cs_6_0 (0 differing lines, N=16,32,60,128,256).
* N=11, 64, 96, 129, 512, minmax with 60, minmax=2 and a missing define are rejected. 12..63 compile.
Decision: original permutations ship as cs_6_0 (wider device support), min/max as cs_6_6.

## P7-E004 GPU correctness (E)
`phase7.py correctness` (run001): 708 cases, 1010 comparisons, 0 failures; N=12,13,16,32,60,63,128,256,
flags 0,1,2,4,7, sizes 1x1 to 4K. GPU-based validation: 20 jobs, 0 messages. Right-edge hole at 960x540,
light (0.6,0.6,0.5): 12 receivers (harness camera), unchanged. The standalone example, with its own
camera and scene, has 13 unwritten pixels in column 959.

## P7-E005 performance (F), complete pass, matrix set, ratio of geometric means
| pair | ratio | worst | gate |
| --- | --- | --- | --- |
| sss/16 vs orig/16 (run043) | 0.986 | 0.990 | pass |
| sss/32 vs orig/32 (run048; run044 was load-contaminated) | 0.979 | 0.983 | pass |
| sss/60 vs orig/60 (run045) | 0.985 | 0.992 | pass |
| sssmm16/128 vs mm16/128 (run046) | 1.000 | 1.001 | pass |
| sssmm16/256 vs mm16/256 (run047) | 1.000 | 1.003 | pass |
| min/max vs original, 128 | 0.887 | | pass (>= 5 % faster) |
| min/max vs original, 256 | 0.772 | | pass |

Intel UHD 770, 12 cases, sss/N vs orig/N: geomean 0.956, worst 1.005 (`outputs/phase7/intel/run001`).
A/A: 0.999 to 1.040 worst case.

## P7-E006 package (G)
`tools/release/make_release.py`; `tests/package_smoke.ps1` passed from a fresh extraction (isolated
compile, invalid counts, build, selection test, example with debug layer on both paths).

## Deviations from the plan
* Documents shipped in the package live in `release/docs/`, to keep the Phase 0-5 `docs/integration.md`
  and `docs/runbook.md` intact.
* No git commits (not permitted in this session); the manifest records HEAD plus `uncommitted_changes`.
* Research variants are retained in place (matrix below) instead of being moved to an archive folder.

## Archive matrix (all retained in the repository, none in the package)
| Method IDs | Phase | Status |
| --- | --- | --- |
| orig, ref32 | 0 | control; product original path derives from upstream |
| pyramid, far_lin, far_hiz(+det, skip, half, comp, compn), far_*d | 1-4 | not adopted |
| temporal_reproj, temporal_clamp | 4 | not adopted |
| det, detmm16, resolve, owner_clear | 5-6 | research only |
| mm4, mm8, mm32 | 6 | not adopted |
| mm16 | 6 | **product** (extended path) |
| co8, co16, co32, adapt | 6 | not adopted |
| owned, ownedmm16 (+recown) | 6.1 | research only (P7-E001) |
| rec*, diag* | all | test instrumentation |
| near/far split (far_* with nearKernel) | 6.1 | rejected (seam) |

## P7-E007 Codex code review (`review --wait`): 3 findings, all fixed
1. P1: light positions beyond int range reached upstream's float-to-int conversion. The host now rejects
   pixel positions above 1e9; tests added.
2. P2: the example failed where the runtime rejects the SM 6.6 query value. It now retries downwards.
3. P2: `sss_harness` did not depend on the product and Phase 7 test shaders. Dependencies added.

After the fixes: build, selection test, example with debug layer on both GPUs, package smoke test passed.
The shaders did not change after the final `test.ps1` run (correctness run002: 0 failures).

## P7-E008 path difference in the example at 256 samples
Min/max and original differ in ~100 of 921,600 pixels. Over 8 runs each, min/max varies against itself by
up to 116 pixels and original by up to 119; across paths 89..128; no pixel has disjoint value sets.
Consistent with inherited overlapping writers.

# Phase 7.1 (plan: RESEARCH_PLAN4.md). Policy `configs/phase7_1/policy.json`

## P71-E000 reference (A)
rc.1 frozen (`outputs/phase7_1/reference`, zip 68c27206...). Package smoke from extraction and `test.ps1`
passed before any change. The Godot GLSL the plan mentions is not in the repository; no code borrowed.

## P71-E001 design review (Codex adversarial): needs-attention, 2 high, 2 medium
Accepted: lattice footprint semantics, neutral border/sky samples, integer receiver fetch in owned mode.
Rejected: "tight READ_COUNT saves nothing" (upstream N/64+2 is 4 at 128; table in the design).

## P71-E002 parallel rays (B)
330 cases against a double-precision reference: max error 0.094 LSB, 1 writer per pixel, min/max bit exact,
10 identical repeats (parallel/run003, run again in test.ps1). Two earlier runs failed because the
reference did not follow the design (border rule; thickness scale in offset mode); shader unchanged.

## P71-E003 DEFECT in rc.1 and upstream: clip w == 0 shadows march the wrong way
CPU code places the light on the positive side (w clamped to +1.28e-4) but sets the side flag from
`w > 0`. Against the geometric ray cast (parallel/run006): rc.1 error 0.66-0.75, host-corrected finite
dispatch and parallel path 0.001-0.019. Affects every directional light under an orthographic
projection. Fixed in the host (`lightCoordinate[3] = 1` when w == 0); upstream header unmodified.

## P71-E004 ownership (C)
117 cases, N=16,60,63,128,256: 1 writer per pixel (on-screen light pixel excepted), fetched texel = stored
pixel, sownmm16 == sown, 10 identical repeats, out-of-range light refused, negative control sees 64,739
double writes. Scalar reference: 2 of 53,588 receivers above 2 LSB (max 43 LSB; within the frozen 0.02 %).
1,894 of 178 M pixels differ from every upstream writer value (0.001 %; Phase 6.1: 0.027 %).

## P71-E005 sample counts (D)
Tight READ_COUNT: same output as upstream writers, min/max 6 % (128) and 3 % (256) faster. ADOPT.
127/255: same speed as tight 128/256, slightly higher error. REJECT. 63: 4 % slower, error -0.8 %. No change.

## P71-E006 jitter (E)
On/off compiles, deterministic on parallel rays, min/max equal to exhaustive. Absolute error against the
binary reference: -0.8 % to +3 % (gate -5 %). That metric cannot show accumulation gains (mean of |f-ref|
equals |mean f - ref| for ref in {0,1}), which was noticed after the policy was frozen; squared error
improves 11-25 % after 8 frames, partly because single frames are softer. Research only.

## P71-E007 Codex code review: 3 findings (test tooling), all fixed
hizr after owned fallback; reference markers counted as targets (quality runs repeated); "#tag" aliases
changing constants.

## P71-E008 timing (F)
Runs 049-059 under outputs/phase6/benchmarks, parallel timing outputs/phase7_1/benchmarks. Retained
kernels vs rc.1: ratios 0.94-1.001 (gate 1.02 / 1.05). Run050, 051, 053 were load-contaminated and
repeated (057, 058); the 32-sample repeat (059) was also flagged (load up to 35 %) with A/A 0.999.
Parallel vs finite at the same w == 0 light: 21-47 % less time. Owned overhead: 16-27 % short, 6-10 %
min/max, ~1 % original 128/256.

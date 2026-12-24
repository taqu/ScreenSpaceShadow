# Final report - Screen space shadows, Phases 0-5

## Outcome
One speed optimisation is accepted, limited to long reaches. Two quality/coverage modes are
opt-in. Everything else was rejected on measurement.

| Phase | Candidate | Decision | Measured against | Key result |
| --- | --- | --- | --- | --- |
| 0 | Official Bend baseline | GO | - | 1080p: 79 us at 60 samples, 290 us at 256 |
| 1 | Wave-local 1D min/max (`mm16` through `auto`) | **ACCEPT** | `orig`, equal reach | geomean -7.9% over 136 cases; -15% at 128 and -25% at 256 samples |
| 2 | Wave-coherent traversal (`co8/16/32`) | REJECT | `mm16` | no gain |
| 3 | Global min/max hierarchy hybrid | REJECT as default; **opt-in** `orig/32+hiz/256` | `orig/256`, `auto/256` | held-out recall 0.81 vs 0.69; 1.43x / 1.89x time |
| 4 | Receiver bias, thickness presets | REJECT | constant thickness | at most 7% fewer false positives at acceptable recall |
| 4 | Upstream `IgnoreEdgePixels` | **opt-in** `orig/60+edges` | constant thickness | held-out false positives -97%, recall -1.1%, no measurable cost |
| 5 | Temporal reprojection | REJECT | current frame | flicker -45..85%, but lag 5-17 frames (limit 2), 1.55x time |

**Default:** `auto` (`mm16` if fixed Wave32 and samples >= 128, else upstream). At the upstream
default of 60 samples it *is* the upstream shader, so there is no gain there.

## Accepted chain
`orig` (Phase 0) -> `auto` (Phase 1). Phases 2-5 add nothing to the default.

## Environment
RTX 4070 Ti SUPER, driver 32.0.16.1088, fixed 32 lanes; Intel UHD 770, driver 32.0.101.7092,
fixed 16 lanes; Windows 11; D3D12, SM 6.6, DXC 1.8.0.4907; MSVC 19.51. Reference provenance:
`third_party/bend_sss/PROVENANCE.md`.

## Timing method and boundaries
Native D3D12 timestamps. "Complete" = mask clear, every shadow pass (pyramid, far, temporal where
used) and barriers. Depth upload, readback, pipeline creation and presentation are excluded;
dispatch-list generation is under 1 us on the CPU. Back-to-back hot-cache iterations, variants
interleaved every 10, 5 runs x 200 iterations, with an A/A control (the baseline twice). Clean
runs have A/A geomean deviation <= 0.07%.

Full-matrix 4K medians (us): `orig` 254 / 309 / 612 / 1149 at 16 / 60 / 128 / 256 samples.
Per-case median, p10, p95, min, max and run spread are in each run's `summary.csv`.

## Intel (reported separately; baseline only)
Wave32 pipelines cannot be created, so only upstream runs; `auto` falls back to it and the hybrid
is refused with a diagnostic. 122 correctness cases: no coverage failures; 0.41% of pixels differ
from NVIDIA. 1080p about 2.1 ms (60 samples) and 7.9-8.8 ms (256). 4 of the 16 benchmark cases
exceeded the 5% run spread, so these are characterisation only.

## Correctness
- Exact gate: one result record per writer thread, compared bit for bit, plus every mask value
  being one of its pixel's writer values. 0 mismatches and 0 rejected contributing samples.
- CPU predicate oracle: 4,000,000 adversarial trials, 0 violations. A deliberately loosened
  threshold was detected by all three checks.
- Pyramid equals exhaustive reduction (80 cases); hierarchical equals brute-force march (264 pairs).
- Full regression on the final build (`./test.ps1`): passed (exit 0; phase0 run008, phase1 run005, phase2 run006, phase3 run004,
  phase4 run003, phase5 run004). A clean build from an empty build directory also succeeds.

## Judgement calls and deviations
1. **`auto` was accepted although the tool said `inconclusive`.** 3 cases exceeded the 5% run
   spread in each of two runs; all run the same shader in both arms. See `phase1_report.md`.
2. The `auto` threshold (128) was derived from the same matrix family it was confirmed on. The
   four held-out cases agree (geomean 0.918), but that is a small held-out set.
3. The temporal lag metric was redefined after review, after results had been seen. The threshold
   did not change and the decision (reject) is the same under both definitions.
4. A load precondition and the A/A control were added to the benchmark after the policy was frozen;
   the speed and noise thresholds were not changed.
5. Phases 1-2 were implemented before the Phase 0 timing gate closed (GPU was occupied).
6. PIX and hardware counters were not used (`PLAN2.md`): cache, occupancy, lane activity and ALU
   utilisation are unavailable, so the bottleneck explanation is inference from timing.
7. Codex adversarial review: Phases 1-2 used both cycles (the last two fixes were verified locally
   only); Phases 3-5 used one, its fixes verified by tests. Capability diagnostics and the test
   script added afterwards were not reviewed. No HLSL changed after the last review.

## Known limits and untested
- Upstream output varies slightly between runs (multiply-written pixels); the light's own pixel is unwritten.
- Screen-space methods cannot recover occluders absent from depth.
- Untested: AMD, Wave64, other NVIDIA generations, 32/128-thread group layouts, point/spot lights,
  MSAA, engine integration, `edges` combined with `auto` or `hiz`.
- Scenes are procedural boxes, planes and slopes; results may not transfer to production content.
- The far pass is unfiltered and hard-edged; its thickness/bias (0.01 / 0.002) were not tuned.

## Where things are
Integration: `integration.md`. Commands: `runbook.md`. Per phase: `phase0_report.md` ...
`phase5_report.md`. Ledger: `outputs/research_status.json`. Raw evidence under `outputs/` is
machine-local (ignored by git): keep or archive it if the numbers need to be auditable.
`outputs/phase2/bench-full/run001` holds the Phase 0-2 full matrix; `outputs/phase0/bench-full/run001`
is invalid (contention).

## Suggested follow-ups (not done)
Profile with hardware counters; test a lower `auto` threshold on a larger held-out set; reduced
resolution or tile culling for the far pass; object motion vectors and a percentile lag policy
before revisiting temporal filtering.

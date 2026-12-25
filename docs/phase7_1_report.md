# Phase 7.1 report

Local candidate: `outputs/phase7_1/release/screen-space-shadows-0.2.0-rc.1.zip` (not published). rc.1 is
unchanged. Devices: RTX 4060 Ti, Intel UHD 770. RTX 4070 Ti SUPER: DEFERRED, NOT RUN.

## Important: rc.1 defect
With clip w == 0 (every directional light under an orthographic projection) rc.1 casts shadows the wrong
way. The upstream CPU code does the same. 0.2.0-rc.1 fixes it in the host library. Do not ship rc.1.

## Decisions
| Item | Result | Decision |
| --- | --- | --- |
| w == 0 light-side fix | PASS | ACCEPT |
| Parallel-ray kernels | PASS, 21-47 % faster than the finite dispatch there | ACCEPT, used when w == 0 |
| Near-parallel approximation | NOT APPLICABLE | not implemented |
| Ownership, parallel | PASS (by construction and measured) | ACCEPT |
| Ownership, finite | PASS; 2 of 53,588 scalar outliers | OPT-IN; default unchanged |
| Tight READ_COUNT at 128/256 | PASS, 3-6 % faster min/max | ACCEPT |
| 127 / 255 samples | no gain | REJECT |
| 63 instead of 60 | +4 % cost, small quality change | REJECT |
| Depth jitter | correct; frozen quality gate not met | REJECT for packaging (research define) |
| AMD, other NVIDIA, variable wave size | BLOCKED (no hardware) | |

## Correctness evidence
`outputs/phase7_1/final/final_test.log` (full regression, exit 0), `final/run001` (GPU-based validation,
60 jobs, 0 messages), `final/package_smoke.log`, EXPERIMENT_LOG3.md P71-E002..E004.

## Configurations in the package
See `release/docs/shader_configuration.md`; timings in `release/docs/benchmarks.md`. Actual sample counts:
12..63, 128, 256. No TAA is assumed anywhere.

## Limitations
* Default finite kernels keep overlapping writers and the upstream edge-column hole; owned mode removes
  both, within +-2^20 light pixels, on 32-lane devices with 64-bit integers.
* Parallel rays apply to w == 0 exactly. A perspective camera meets it only when the host produces it;
  nearly parallel lights use the finite path, where upstream precision applies.
* Owned values are evaluated at the stored texel and differ from upstream at 0.001 % of pixels.
* Performance measured on one NVIDIA GPU (parallel also on Intel).

## Remaining for the owner
Commit (the manifest records uncommitted changes), confirm the copyright holder "taqu", decide on
publication, and whether to withdraw rc.1. 4070 verification: phase7_1_runbook.md.

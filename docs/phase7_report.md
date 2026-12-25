# Phase 7 report: production consolidation

Release candidate `outputs/phase7/release/screen-space-shadows-0.1.0-rc.1.zip` (local, not published).

## Delivered
`shaders/ScreenSpaceShadows.hlsl` (single file), host API, minimal D3D12 example, selection tests,
package smoke test, compile manifest, documentation in `release/`, screenshots (`outputs/phase7/montage.png`:
60, 128, 256 samples and the min/max-vs-original difference).

## Gates
| Gate | Result | Evidence |
| --- | --- | --- |
| A baseline before changes | PASS | baseline_test.log |
| Single file compiles in isolation; invalid permutations rejected | PASS | P7-E003, package_smoke.log |
| Instruction identity with validated kernels | PASS (one annotation difference) | P7-E003 |
| Sample matches upstream writers; no new holes | PASS | P7-E004, final_test.log |
| Debug layer / GPU-based validation | PASS / PASS | P7-E004 |
| Host selection and fallback | PASS | selection_test |
| Fallback on a non-Wave32 device (Intel) | PASS | example run, P7-E005 |
| Original not slower than 2 % (geomean), 5 % (worst) | PASS | P7-E005 |
| Extended equals previous mm16; >= 5 % faster than original | PASS | P7-E005 |
| Full regression | PASS | final_test.log |
| Package from allowlist, fresh extraction | PASS | package_smoke.log |
| License notices | PASS | LICENSE, NOTICE, third_party |
| Ownership (8.3) | NOT APPLICABLE (excluded) | P7-E001 |
| AMD, other NVIDIA generations, variable wave size on hardware | BLOCKED (no hardware) | |
| Integration in a game frame | NOT APPLICABLE | |

## Open items for the owner
* The changes are not committed; `MANIFEST.json` records `uncommitted_changes: true`. Rebuild the
  package after committing to get a clean revision.
* Copyright holder in LICENSE / NOTICE is "taqu"; confirm before publishing.
* Publishing, tagging and pushing were not done.

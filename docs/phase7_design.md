# Phase 7 consolidation design (for review before release)

Plan: `../RESEARCH_PLAN3.md`. Policy: `../configs/phase7/policy.json`.

## Production shader `shaders/ScreenSpaceShadows.hlsl`
One file, no includes. Defines: `SSS_SAMPLE_COUNT` (12..63, 128, 256), `SSS_USE_MINMAX` (0/1, only with
128/256). Anything else is `#error`.
* `MINMAX=0`: the upstream `bend_sss_gpu.h` code, copied verbatim (short counts and the 128/256
  fallback). No `[WaveSize]`, profile `cs_6_0`.
* `MINMAX=1`: the accepted `mm16` function (16-entry wave-local block rejection), `[WaveSize(32)]`,
  `cs_6_6`, `numthreads(64)`.
* Research switches (diagnostics, adaptive bias, coherent, atomic owner, ownership) are removed.
* Constant buffer keeps the first 14 dwords of the research layout (same offsets), drops the rest.
Verification: DXIL instruction streams compared with the pre-consolidation controls; GPU output checked
against writer records; exhaustive rejection oracle on the controls stays in the research tree.

## Ownership: excluded
`owned`/`ownedmm16` stay research-only (plan 8.3: adjacent-receiver values unresolved, no predeclared
policy, one GPU). Production keeps upstream dispatch bounds, so the upstream unwritten-receiver defect
and overlapping-writer nondeterminism remain and are documented.

## Host (`host/`)
* Selection: N 12..63 original; 128/256 MinMax when WaveOps, SM >= 6.6, wave lanes exactly 32 and PSO
  creation succeeds, otherwise original at the same N (labelled fallback); every other N is an error
  listing the choices. Original needs WaveOps and SM 6.0.
* Dispatch list: unmodified `bend_sss_cpu.h`, bounds [0, size], wave size 64.
* Mask cleared to 1, R8_UNORM or R32_FLOAT, no barrier required between a light's dispatches.

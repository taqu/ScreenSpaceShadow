# Phase 6.1 integration

Default selection is unchanged (see docs/phase6_integration.md). `owned` is opt-in.

**Use `owned` / `ownedmm16` when** bit-stable masks and full coverage are required. Requires SM 6.6,
fixed Wave32 (`[WaveSize(32)]`), Int64ShaderOps, sample counts 16/32/60/64/96/128/192/256 (tested:
60, 64, 128, 256, and 32 as split near pass).
* Build the dispatch list with render bounds min = (-1,-1), max = (width+1, height+1).
* Bindings and constants as upstream; output UAV as upstream; no extra resources.
* Clear the mask to 1 (lit). The projected-light pixel is never written; that is its defined value.
* If |projected light x or y| > 2^20 px, use `det` (needs its owner buffer) or `orig`.
* Barriers: as upstream (none required between the dispatches of the list for owned stores).
* Mask polarity: 1 = lit, 0 = shadowed. Values are the upstream soft response.
* Ownership was verified with DXC (Vulkan SDK 1.4.363.0), driver 32.0.16.1088: rerun
  `phase6_1.py correctness` after changing compiler, driver or GPU.

Research-only composition: `owned/32+hiz/N+fromK` (pyramid build, then far march writing 0).

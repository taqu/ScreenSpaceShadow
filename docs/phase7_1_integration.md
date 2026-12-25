# Phase 7.1 integration changes (from 0.1.0-rc.1)

Full guide: `../release/docs/integration.md`; shader and ABI: `../release/docs/shader_configuration.md`.

1. **Update the host library.** `buildDispatchList` now handles clip w == 0 correctly (rc.1 cast
   those shadows the wrong way). No shader change is needed for this fix.
2. Optional parallel pipeline: `options.parallel = sss::isParallelLight(lp)`, dispatch with
   `buildParallelDispatchList`.
3. Optional ownership: `options.owned = true`, dispatch with `buildDispatchList(..., selection.owned)`.
   Needs 64-bit integer shader ops and a fixed 32-lane device; otherwise selection fails explicitly.
4. New source file `host/src/parallel.cpp`.

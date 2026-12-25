# Integration

Copy `shaders/ScreenSpaceShadows.hlsl`, `host/` and `third_party/bend_sss/bend_sss_cpu.h`.
`examples/minimal/main.cpp` is a complete D3D12 implementation of the steps below.

1. **Capabilities** (`sss::Caps`): highest shader model, `WaveOps`, `WaveLaneCountMin/Max`. Older
   runtimes fail the shader-model query for values they do not know; retry from 6.6 downwards.
2. **Pipeline**: `sss::createPipeline(samples, caps, options, create)`, with `options.parallel =
   sss::isParallelLight(lightProjection)` and `options.owned` if one writer per pixel is required
   (an unsupported request is an error, never silently dropped). Keep one pipeline per combination used. `create(file)` builds the
   compute PSO and returns false on failure. Check `status`; log `message` and `fallback`. Cache the
   PSO: the key is the file name, compiler version and root signature. Nothing is selected per frame.
3. **Root signature**: b0 (14 root constants), t0 and u0 tables, static sampler s0
   (see shader_configuration.md).
4. **Per light**: `lightProjection = {direction to the light, 0} * viewProjection` (row vector, no
   w divide). `sss::buildDispatchList(lightProjection, width, height, list, error, selection.owned)`, or
   `sss::buildParallelDispatchList` for the parallel pipeline. Parallel means exactly w == 0: every
   directional light under an orthographic projection, and a perspective view whose light is
   perpendicular to the view axis. Nearly parallel lights use the finite path.
5. **Resources**: depth in `NON_PIXEL_SHADER_RESOURCE`; mask (R8_UNORM or R32_FLOAT, render size) in
   `UNORDERED_ACCESS`. Clear the mask to 1, then UAV barrier.
6. **Dispatch**: for each entry set `sss::makeConstants(list, i, ...)` and
   `Dispatch(groupsX, groupsY, groupsZ)`. No barrier between the dispatches of one light.
7. UAV barrier, then transition the mask for consumption.

## Conventions
* Depth: reversed-Z (far 0, near 1), non-linear device depth. Other conventions are not validated.
* Mask: 1 = lit, 0 = shadowed, soft values between. Composite as `lighting *= mask`.
* Memory: the mask only. No history, hierarchy, owner buffer or extra pass. Group-shared memory is
  declared by the shader.
* Inputs rejected by the host: size 0 or above 16384; non-finite, all-zero or > 1e6 light projection,
  and a light position beyond +-1e9 pixels.

## Behaviour inherited from the upstream algorithm
* Several threads can write the same pixel with different values, so results can differ between
  identical runs (the earlier research measured up to 10,393 pixels changing).
* The CPU bounds quadrants with the rounded light position while the shader floors it; for some light
  positions an edge column is never written and stays at the clear value (12 receivers at 960x540 with
  light (0.6, 0.6, 0.5), default camera of the research harness).

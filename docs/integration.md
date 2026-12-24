# Integration

## Modes
| Mode | Spec | Use | Requirements |
| --- | --- | --- | --- |
| **Default** | `auto` | `mm16` when samples >= 128 on a fixed 32-lane device, otherwise upstream. Same mask as upstream. | upstream runs on any SM 6.x wave-ops device |
| Baseline | `orig` | unmodified Bend | none beyond upstream |
| Quality preset (opt-in) | `orig/60+edges` | upstream `IgnoreEdgePixels`: removes most distant self-shadowing; may thin foliage edges | none |
| Extended coverage (opt-in) | `orig/32+hiz/256` | higher recall, hard-edged far field, about 1.9x the time of `auto/256` | fixed Wave32 |

Rejected and never selected automatically: `mm4`, `mm8`, `mm32`, `co*`, `adapt`, `reproj`, `clamp`.
Not validated: combining the two opt-in modes, or `edges` with `auto`.

## Capability check and fallback
Query `D3D12_FEATURE_D3D12_OPTIONS1`: the Wave32 paths require `WaveOps` and
`WaveLaneCountMin == WaveLaneCountMax == 32` (verify once with `shaders/wave_probe.hlsl`; a range
alone is not proof on other hardware). Otherwise use the upstream kernel. See `resolveKernel()`.

## Resources (root signature, `src/gpu.h`)
| Slot | Content |
| --- | --- |
| b0 | 32-bit root constants (`common.hlsli`; `pyramid.hlsli` for far passes) |
| t0 | depth, R32_FLOAT, reversed-Z, far = 0 |
| u0 | mask, R8_UNORM or R32_FLOAT, clear to 1, 1 = lit |
| u1 | diagnostics only |
| u2 | pyramid buffer `float2[sum of ceil-divided levels]` (hybrid) |
| s0 | point sampler, border = transparent black (far) |

## Kernels (entry `main`, `cs_6_6`, built by `CMakeLists.txt`)
- Near: `orig_s<N>.cso` (`sss_main.hlsl`, UPSTREAM=1), `mm16_s<N>.cso`; `numthreads(64,1,1)`;
  `<N>` in 16, 32, 60, 64, 128, 256.
- Far: `pyramid.cso` (one dispatch per level, UAV barrier between), `far_hiz.cso`; `numthreads(8,8,1)`.

## Frame sequence
1. CPU: `Bend::BuildDispatchList(lightClip, viewport, {0,0}, viewport, false, 64)` (< 1 us).
2. Depth in non-pixel-shader-resource state; mask cleared, UAV barrier.
3. (Hybrid) build the pyramid.
4. For each dispatch: set `WaveOffset`, `Dispatch(WaveCount)`. No barriers between dispatches.
5. (Hybrid) UAV barrier; dispatch the far pass over the screen in 8x8 groups.
6. UAV barrier before reading the mask.

## Known behaviour and limits
- Upstream writes some pixels from several threads; the mask varies slightly between runs.
- The pixel containing the projected light is not written (clear value remains).
- No screen-space method can see occluders absent from the depth buffer.
- Directional lights, single-sample depth, full resolution only. Performance measured on one
  GPU (RTX 4070 Ti SUPER, driver 32.0.16.1088). AMD and Wave64 are untested.

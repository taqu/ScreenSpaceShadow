# Shader configuration

`shaders/ScreenSpaceShadows.hlsl`, entry point `main`, no includes. `release/compile_manifest.json`
is the list of packaged permutations.

| Define | Values |
| --- | --- |
| `SSS_SAMPLE_COUNT` | 12..63, 128, 256 (required) |
| `SSS_USE_MINMAX` | 0 (default), 1 only with 128 or 256 |
| `SSS_PARALLEL` | 0 (default), 1: light at infinity on screen (clip w == 0) |
| `SSS_OWNED` | 0 (default), 1: one writer per pixel for finite lights; not with `SSS_PARALLEL` |
| `SSS_ENABLE_JITTER` | 0 (default), 1: research only, not packaged, no host support |

| Product configuration | Profile | Device requirement | File |
| --- | --- | --- | --- |
| Short (N = 16, 32, 60 packaged; 12..63 from source) | cs_6_0 | wave operations | `sss_sN.cso` |
| Extended 128 / 256 | cs_6_6, `[WaveSize(32)]` | 32-lane device | `sssmm16_sN.cso` |
| Original at 128 / 256 (fallback) | cs_6_0 | wave operations | `sss_sN.cso` |
| Parallel rays | as above | as above | `sss_par_sN.cso`, `sssmm16_par_sN.cso` |
| Owned (opt-in) | as above | 64-bit integer ops and a fixed 32-lane device | `sss_own_sN.cso`, `sssmm16_own_sN.cso` |

All use `numthreads(64,1,1)` with 64-wide logical sharing (on a 32-lane device a group is two waves).
Other sample counts are compile errors, and the host rejects them without rounding. N is a sample
count along the projected ray (about one sample per pixel of major-axis distance), not a distance.

## Which configuration writes what
| Configuration | Writers per pixel | Repeatable | Pixels never written (clear the mask to 1) |
| --- | --- | --- | --- |
| Default finite (original and min/max) | one or more (inherited) | no | background with early out; an edge column for some light positions (inherited) |
| Parallel | exactly one | yes | background with early out |
| Owned (opt-in) | one | yes | the pixel under an on-screen light; background with early out |

## Ownership
* **Parallel rays** write every pixel exactly once by construction (integer lattice, no atomics).
* **Owned** (`SSS_OWNED=1`) does the same for finite lights whose screen position is within
  +-2^20 pixels. It evaluates each receiver at the texel it stores, so results differ slightly from
  the default kernels, and it needs the padded dispatch bounds of `buildDispatchList(..., true)`.
  The pixel under an on-screen light is never written (clear the mask to 1).
* The default finite kernels keep upstream behaviour: overlapping writers, not repeatable.

## ABI (version 0.2)
| Binding | Content |
| --- | --- |
| b0 | 14 dwords, `sss::Constants` |
| t0 | `Texture2D<float>` depth, single sample |
| u0 | `RWTexture2D<float>` mask |
| s0 | point sampler, clamp to **border**, border colour = far depth (transparent black for reversed-Z) |

| Byte offset | Field |
| --- | --- |
| 0 | float4 light coordinate (dispatch list) |
| 16 | int2 wave offset (per dispatch) |
| 24, 28 | far depth, near depth |
| 32 | float2 1 / depth size |
| 40, 44, 48 | surface thickness (0.005), bilinear threshold (0.02), contrast (4) |
| 52 | flags: 1 early out, 2 ignore edge pixels, 4 bilinear offset mode |

With `SSS_PARALLEL=1` the same 56 bytes are filled by `buildParallelDispatchList`:
offset 0 = slope in 16.16 fixed point (integer bits), 4 = depth step per pixel, 8 = side of the light
(+1 / -1), 12 = 1 if x is the major axis; offset 16 = render size.

The research tree's constant buffer is longer; its first 14 dwords are identical.
An edge-clamp sampler at s0 is wrong: off-screen samples must read far depth.

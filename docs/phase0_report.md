# Phase 0 - Original baseline (COMPLETE; decision: GO)

## Summary
The official Bend code is integrated unmodified, builds, passes correctness and is timed with
native D3D12 timestamps. An earlier run (`outputs/phase0/bench-full/run001`) was taken while an
unrelated WSL training job occupied the GPU and remains marked INVALID. PIX and hardware
counters are not used (`PLAN2.md`); those metrics are unavailable, not zero.

| Gate | Result | Evidence |
| --- | --- | --- |
| G0 Reference | PASS | `third_party/bend_sss/PROVENANCE.md` |
| G1 Build/run | PASS | `-WX` kernels, debug layer 0 messages, GPU-based validation subset |
| G2 Correctness | PASS, documented limitations | `outputs/phase0/correctness/run005/` |
| G3 Benchmark | PASS | `outputs/phase2/bench-full/run001/` (`orig`, `ref32`: 136 cases, 5 runs x 200, A/A max 0.8%, no unstable cases) |
| G4 Profiling | PASS on software evidence; hardware counters unavailable | shader counters, static DXIL, timing scaling |
| G5 Decision | GO for Phase 1 at long reach | below |

## Performance (RTX 4070 Ti SUPER, complete pass, median microseconds, `orig`)
| Resolution | 16 | 32 | 60 | 64 | 128 | 256 samples |
| --- | --- | --- | --- | --- | --- | --- |
| 1280x720 | 29 | 30 | 38 | 42 | 74 | 138 |
| 1920x1080 | 65 | 68 | 79 | 88 | 156 | 290 |
| 2560x1440 | 113 | 116 | 137 | 155 | 271 | 507 |
| 3840x2160 | 254 | 260 | 309 | 347 | 612 | 1149 |

`ref32` equals `orig` (geomean 0.9998): the driver already uses 32 lanes. CPU dispatch-list
generation is under 1 us. Scene content barely matters (no early-out by default).

## Bottleneck analysis
- Observation: cost is nearly flat from 16 to 60 samples and then grows about linearly.
  Fetches per thread are `(samples/64 + 2) * 2`: 4, 4, 4, 6, 8, 12.
- Inference (no counters): at short reach, fixed work (fetches, group dispatch, barrier)
  dominates; at long reach the per-sample groupshared loop becomes significant.
  Confidence: medium. Occupancy, cache and ALU utilisation are unmeasured.
- Only a very small fraction of candidate samples can affect the result (0.005-0.08% on plane
  cases), so conservative block rejection is worth testing where the loop dominates.

## Integration and contract
- Upstream `bend_sss_cpu.h` / `bend_sss_gpu.h` are byte-identical to the archive. Wrapper: `shaders/sss_main.hlsl`.
- Depth: R32_FLOAT, finite reversed-Z (near 1, far/clear 0), pixel centres at +0.5, left-handed view space.
  Point sampler with transparent-black border (= far). Mask: visibility, 1 = lit (R32_FLOAT for
  correctness, R8_UNORM for timing), cleared before the pass.
- Upstream defaults: thickness 0.005, bilinear threshold 0.02, contrast 4, 60 samples,
  4 hard, 8 fade-out, early-out off, edge skipping off. Logical group width 64.
- Variants: `orig` (driver-chosen wave size), `ref32` (same source, `[WaveSize(32)]`).

## Hardware
| Adapter | Driver | Wave lanes | Wave32 kernels |
| --- | --- | --- | --- |
| RTX 4070 Ti SUPER (primary) | 32.0.16.1088 | 32 | supported, verified by probe |
| Intel UHD 770 | 32.0.101.7092 | 16 | **unsupported** (PSO creation fails); upstream baseline only |

## Correctness (122 cases)
- Coverage: no invalid values; the only unwritten pixel is the one containing the projected light (upstream).
- **Upstream output is not reproducible run to run.** Several threads of one dispatch write the
  same pixel with different values (up to ~20.5k ambiguous pixels in a case, ~10.4k changing
  between two runs). Serialising dispatches does not help. Comparisons therefore use one record
  per writer thread; these records are bit-identical between runs, and every mask value equals
  one of its pixel's writer values.
- `orig` and `ref32` satisfy the same writer records.
- Intel: no coverage failures; 0.41% of pixels differ from NVIDIA (0.05% by more than 1/255),
  including ambiguous pixels. Reported, not gated.

## Limitations of the original technique observed here
- Self-shadow stripes on distant, grazing ground, even on a bare plane (2,841 false-positive
  pixels in `plane-diag-720p`, 24,571 with the light on screen).
- Against the geometric reference (front-facing receivers, representable occluders, 100-unit rays):
  tuning precision 0.60 / recall 0.19, held-out 0.57 / 0.27. Low recall is expected from a
  60-pixel reach; this is not a like-for-like ray length, so it is context rather than a score.

## Shader-level counts (not hardware counters)
At 60 samples every written pixel evaluates all 60 candidates; only a very small fraction can
affect the result (0.005% on `plane-diag`, 0.08% on the on-screen-light plane case).
Potential block rejection is reported in `phase1_report.md`.

## Not measured
Hardware counters (cache, LDS stalls, occupancy, active lane ratio): unavailable.

# 0.2.0-rc.2 release notes

Qualification of 0.2.0-rc.1 on an RTX 4070 Ti SUPER. Shader, host library and compile manifest are
unchanged from rc.1; no new algorithm or sample count.

* All 21 packaged permutations passed the D3D12 debug layer and GPU-based validation on the new device.
* Orthographic light direction (the 0.1.0-rc.1 defect) checked against analytic expectations.
* Documentation: light-projection contract, write behaviour, and the shader-validator pitfall.
* Package smoke test: verifies the manifest, compiles in the developer shell, covers more variants.
* New tested device and timings (docs/benchmarks.md).

**0.1.0-rc.1 is superseded and defective (wrong shadow direction at clip w == 0). Do not ship it.**

Release candidate, not stable: the copyright holder of the original parts and a release commit still
need the owner's confirmation.

# 0.2.0-rc.1 release notes

## Changes since 0.1.0-rc.1
* **Fixed: lights with clip w == 0 cast shadows the wrong way.** 0.1.0-rc.1 (and the upstream CPU code
  it uses) marched away from the light in that case, which includes every directional light under an
  orthographic projection. `buildDispatchList` now corrects the light-side flag. Upstream's header is
  unmodified. Update the host library even if you keep the old shader binaries.
* Parallel-ray kernels for w == 0: correct depth slope for non-perspective projections, one writer per pixel.
* Optional owned kernels for finite lights: one writer per pixel, repeatable.
* 128 and 256 samples load one block fewer (same output).
* API 0.2, additive.

# 0.1.0-rc.1 release notes

## Included
* The original Bend traversal for short counts and as the 128/256 fallback. At cs_6_0 its DXIL
  instruction stream is identical to the upstream header compiled the same way.
* Min/max 16 for 128/256 on 32-lane devices. Its DXIL instruction stream is identical to the validated
  research kernel (only the declared constant buffer size differs). Rejection is conservative.

## Not included (research results)
* Global depth hierarchy, far march, half resolution, near/far split: cost, seam or 4K quality.
* Temporal filtering, adaptive thickness, coherent block scheduling: rejected earlier.
* Depth jitter: 8-frame accumulation improved the absolute error by 1 % at best (5 % required). The define
  stays in the shader as a research option.
* 127 / 255 samples: no measurable reason to replace 128 / 256.

## Known limitations of the upstream algorithm, unchanged here
* Overlapping writers: results can differ between identical runs.
* Unwritten receivers for some light positions (CPU rounds the light position, shader floors it).
* Grazing surfaces can show striping; `ignoreEdgePixels` reduces it and thins some shadows.

## Tested scope
0.2.0-rc.2: RTX 4070 Ti SUPER (driver 32.0.16.1088, all packaged configurations) and Intel UHD 770
(driver 32.0.101.7092, original and parallel paths); DXC 1.8.0.4907 with Windows SDK validator
1.9.2602.17; reversed-Z only.

0.2.0-rc.1: RTX 4060 Ti (driver 32.0.16.1088), Intel UHD 770 (driver 32.0.101.7088, original and parallel paths;
it has no 64-bit integers, so no owned mode). RTX 4070 Ti SUPER: not run for this version, DXC 1.9.0.5512,
reversed-Z only, sample counts 12, 13, 16, 32, 60, 63, 128, 256. Performance was measured on the
RTX 4060 Ti only. Devices with a variable wave size use the original path.

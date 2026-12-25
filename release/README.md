# Screen Space Shadows 0.2.0-rc.1

One HLSL file for directional screen space shadows in D3D12: the Bend Studio technique, plus a
wave-local min/max acceleration for long shadows.

| Configuration | Sample count | Path | Needs |
| --- | --- | --- | --- |
| Short / Original | 12..63 (packaged: 16, 32, 60; default 60) | upstream Bend traversal | SM 6.0, wave ops |
| Extended128 | 128 | min/max 16 | SM 6.6, 32-lane device |
| Extended256 | 256 | min/max 16 | SM 6.6, 32-lane device |
| Extended fallback | 128, 256 | upstream traversal | SM 6.0, wave ops |

Parallel-ray kernels serve lights at infinity on screen (clip w == 0); opt-in owned kernels give one
writer per pixel for other lights (64-bit integer ops, 32 lanes). Other sample counts are rejected. Inputs: a reversed-Z depth buffer and a directional light. Output:
a mask (1 = lit). No history, hierarchy or extra passes.

## Build and run (Windows x64, Visual Studio with C++, CMake 3.25+, Vulkan SDK for DXC)
    powershell -ExecutionPolicy Bypass -File release/build.ps1
    build/sss_example.exe --samples 256 --out mask.bmp
    build/sss_example.exe --samples 128 --original
    powershell -ExecutionPolicy Bypass -File tests/package_smoke.ps1

Integration: docs/integration.md. Shader defines and ABI: docs/shader_configuration.md.
Timings: docs/benchmarks.md. Scope and limitations: docs/release_notes.md.

## Limitations (read before shipping)
* With the default finite-light kernels results are not deterministic: threads can write the same pixel
  with different values (inherited). Owned and parallel kernels write each pixel once.
* Some light positions leave an edge column unshadowed (inherited).
* Tested on NVIDIA GeForce RTX 4060 Ti (both paths) and Intel UHD 770 (original path only). No AMD or
  other hardware was tested.

License: MIT for original parts, Apache-2.0 for the upstream Bend Studio code (see NOTICE).

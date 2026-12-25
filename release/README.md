# Screen Space Shadows 0.2.0-rc.2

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
The Vulkan SDK's `dxc.exe` ships without the shader validator and loads the first `dxil.dll` on `PATH`.
Another tool's copy (seen: Nsight Graphics 2026.4.1) makes compilation fail with `DXIL container
mismatch`. The scripts below compile in the Visual Studio developer shell, which puts the Windows SDK's
`dxil.dll` first; do the same when you call CMake or DXC yourself.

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
* This candidate was tested on NVIDIA GeForce RTX 4070 Ti SUPER (all configurations) and Intel UHD 770
  (original and parallel paths). An RTX 4060 Ti ran the 0.2.0-rc.1 candidate with the same shader source.
  No AMD or other hardware was tested.

License: MIT for original parts, Apache-2.0 for the upstream Bend Studio code (see NOTICE).

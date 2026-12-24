# Runbook (Windows PowerShell)

Requirements: Visual Studio 2022/2026 C++ toolset, CMake >= 3.25, Ninja, DXC on PATH (used: Vulkan SDK
1.4.313), Python 3 (standard library only). Stop other GPU workloads before timing.

| Task | Command |
| --- | --- |
| Build | `./build.ps1` |
| All correctness tests (nonzero exit on failure) | `./test.ps1` |
| Capabilities | `build/sss_harness.exe caps --adapter NVIDIA --shaders build/shaders` |
| Baseline matrix (Phase 0) | `python tools/benchmark/sssbench.py bench --phase phase0 --variants 'orig,ref32'` |
| Screening (Phases 1-2) | `python tools/benchmark/sssbench.py bench --phase screen --variants 'orig,mm16,co16,mm32,co32' --quick` |
| Finalists | `python tools/benchmark/sssbench.py bench --phase phase2 --variants 'orig,ref32,mm16,co16'` |
| Default-mode confirmation | `python tools/benchmark/sssbench.py bench --phase final --variants 'orig,auto'` |
| Optional modes | `python tools/benchmark/sssbench.py bench --phase phase3 --pipeline --variants 'orig/256,auto/256,orig/16+lin/256,orig/16+hiz/256,orig/32+hiz/256,orig/16+hizr/256,orig/128,orig/16+hiz/128,orig/60,orig/60+edges,orig/60+clamp'` |
| Intel baseline | `python tools/benchmark/sssbench.py bench --phase intel --adapter Intel --variants orig --quick --runs 3` |
| Intel correctness | `python tools/benchmark/crossadapter.py <phase1 correctness run dir> Intel` |

Quote variant lists: PowerShell splits an unquoted comma list into separate arguments.
Select an adapter with `--adapter <substring>`. Results go to a new `outputs/<phase>/<suite>/runNNN/`
each time (machine-local, not in git). No GPU captures are used; hardware counters are unavailable.
A benchmark refuses to start when the adapter is busy (`--force` runs it, never yielding a pass).
The `vswhere.exe` message from the VS developer shell is harmless.

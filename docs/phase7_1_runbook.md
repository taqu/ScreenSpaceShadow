# Phase 7.1 runbook (PowerShell, from the repository root)

    powershell -NoProfile -File test.ps1                                   # build + every regression
    python tools/benchmark/phase71.py parallel                             # parallel rays vs reference
    python tools/benchmark/phase71.py ownership
    python tools/benchmark/phase71.py jitter
    python tools/benchmark/phase71_quality.py samples                      # also: jitter, parallel_edge
    powershell -NoProfile -File tools/benchmark/build_rc1_controls.ps1     # rc.1 timing controls
    python tools/benchmark/phase6.py bench --set matrix --variants "rc1/60,sss/60,sown/60"
    python tools/benchmark/phase6.py bench --set matrix --variants "rc1mm16/128,sssmm16/128,sownmm16/128"
    python tools/benchmark/bench_table.py outputs/phase6/benchmarks/runNNN
    python tools/benchmark/phase71_bench.py parallel                       # optional argument: Intel
    python tools/release/make_release.py                                   # outputs/phase7_1/release
    # extract the zip to an empty directory, then:
    powershell -ExecutionPolicy Bypass -File <directory>\tests\package_smoke.ps1

The frozen reference is in `outputs/phase7_1/reference` (rc.1 zip, its shader, hashes).

## RTX 4070 Ti SUPER — DEFERRED, NOT RUN
No result in this repository for Phase 7 or 7.1 comes from that card. Earlier Phase 0-5 results on it
do not substitute. On a machine with the card, `outputs/phase7_1/reference` copied over:

1. `.\build.ps1` then `.\build\sss_harness.exe caps --adapter NVIDIA` (expect 32-32 lanes).
2. `powershell -NoProfile -File test.ps1` — pass: exit 0.
3. `.\build\sss_example.exe --adapter 4070 --samples 256 --debug --out mask.bmp` (expect min/max), and
   with `--owned`, and with `--light 0.4,7,2.7` — pass: exit 0, selections as printed on the 4060 Ti.
4. `powershell -NoProfile -File tools/benchmark/build_rc1_controls.ps1`, then the four benchmark
   commands above. Gates: `configs/phase7_1/policy.json` (`timing`).
5. Package smoke test from an extracted zip — pass: `PACKAGE SMOKE TEST PASSED`.

Every script writes a new `runNNN` directory, so existing evidence is not overwritten. Append the run
IDs, driver version and results under a new heading in `docs/EXPERIMENT_LOG3.md`. If the machine has
another NVIDIA card too, check the adapter name in each run's `environment` record.

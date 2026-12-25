# Phase 6 runbook (PowerShell)

| Task | Command |
| --- | --- |
| Build | `./build.ps1` |
| Full regression (all phases) | `./test.ps1` |
| Cylinder and bounds selftests | `build/sss_harness.exe selftest` |
| Ownership, far-pass exactness, march oracle | `python tools/benchmark/phase6.py correctness` |
| Quality (`tuning`, `heldout`, `final_regression`) | `python tools/benchmark/phase6.py quality --set heldout --variants 'orig/256,det/32+hiz/256+skip0+edges+from4'` |
| Timing (add `matrix` for 4 resolutions) | `python tools/benchmark/phase6.py bench --set heldout --variants 'orig/256,auto/256,det/256'` |
| Motion stability | `python tools/benchmark/phase6.py sequence --variants 'orig/256,det/256'` |
| Masks and error maps | `python tools/benchmark/phase6.py images --set heldout --variants 'orig/256' --ids heldout-fence-9101` |
| Intel refusal / fallback | `build/sss_harness.exe run <job file> --out <jsonl> --adapter Intel --shaders build/shaders` |

- The adapter for `phase6.py` is fixed to NVIDIA. Quote variant lists in PowerShell.
- `bench` refuses a busy GPU; `--force` runs it and marks the summary `contaminated`.
- Each run writes a new `outputs/phase6/<kind>/runNNN/`. There is no automatic resume: rerun the
  command and compare `environment.source_sha256` / `shader_sha256` in `summary.json`.
- There is no separate plot generator; report tables come from `summary.json` / `summary.csv`.

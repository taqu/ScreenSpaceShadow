# Final release runbook (PowerShell, from the repository root)

Needs Visual Studio with C++, CMake 3.25+, the Vulkan SDK (`VULKAN_SDK`), the Windows SDK, Python 3.
Close GPU-heavy programs before timing. Scripts write a new `runNNN` directory and do not overwrite.

`dxc.exe` of the Vulkan SDK loads the first `dxil.dll` on `PATH`; build through the scripts below, which
put the Windows SDK's first.

## Clean build and adapter selection
    Remove-Item -Recurse -Force build            # generated files only
    powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1
    .\build\sss_harness.exe caps --adapter "RTX 4070 Ti SUPER" --shaders build\shaders   # expect lanes 32-32

The Phase 0-7.1 scripts select the adapter by the substring "NVIDIA"; on a machine with two NVIDIA cards,
check the name in each run's `environment` record. `final_qual.py` defaults to the 4070 Ti SUPER
(`--adapter` overrides).

## Regression and qualification
    powershell -NoProfile -ExecutionPolicy Bypass -File test.ps1
    python tools/benchmark/final_qual.py shipping      # 21 packaged binaries, GPU-based validation
    python tools/benchmark/final_qual.py ortho
    python tools/benchmark/final_qual.py short
    python tools/benchmark/final_qual.py readcount
    python tools/benchmark/final_qual.py range
    python tools/benchmark/final_qual.py outliers
    python tools/benchmark/owned_scalar.py outputs\final_release\validation\outliers\run001
    python tools/benchmark/final_qual.py negative

Pass: exit 0. The last step of `test.ps1` (`phase71.py jitter`, not a product feature) compares single
runs of nondeterministic kernels and can exit 1 by a few pixels (report, section 3); every step before it
has passed when that happens. `shipping` needs the build above; `readcount` and `bench` compile
their controls themselves.

## Timing
    python tools/benchmark/final_qual.py bench
    python tools/benchmark/final_qual.py bench --alternate --groups short60,ext128,ext256,par256

Pass: every group `STABLE`; gates as in `configs/phase7_1/policy.json` (`timing`).

## Package and fresh smoke test
    python tools/release/make_release.py        # refuses to overwrite an existing archive
    Get-Content outputs\final_release\release\*.sha256
    $d = Join-Path $env:TEMP ("sss_smoke_" + [guid]::NewGuid().ToString("N"))
    Expand-Archive outputs\final_release\release\screen-space-shadows-0.2.0-rc.2.zip $d
    powershell -NoProfile -ExecutionPolicy Bypass -File "$d\screen-space-shadows-0.2.0-rc.2\tests\package_smoke.ps1" -Adapter "RTX 4070 Ti SUPER"
    powershell -NoProfile -ExecutionPolicy Bypass -File "$d\screen-space-shadows-0.2.0-rc.2\tests\package_smoke.ps1" -Adapter "Intel" -NoOwned

Pass: `PACKAGE SMOKE TEST PASSED`. The second run needs an empty `build` in the extraction; extract again
if the first one has configured it.

## Owner only - NOT EXECUTED
After confirming the attribution:

    # set VERSION = "0.2.0" in tools/release/make_release.py and the version in release/README.md,
    # release/NOTICE and release/docs/release_notes.md, then review:
    git status
    git add CMakeLists.txt src tools tests release docs RESEARCH_PLAN5.md CLAUDE.md
    git commit -m "Release 0.2.0"
    python tools/release/make_release.py        # expect "uncommitted_changes": false in MANIFEST.json
    # rerun the smoke test above on the new archive, then, if publishing:
    git tag v0.2.0
    git push origin main v0.2.0
    gh release create v0.2.0 outputs\final_release\release\screen-space-shadows-0.2.0.zip outputs\final_release\release\screen-space-shadows-0.2.0.zip.sha256

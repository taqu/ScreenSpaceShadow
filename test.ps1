# Full correctness regression. Exits nonzero on the first failure.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
function Invoke-Step { & $args[0] @($args | Select-Object -Skip 1); if ($LASTEXITCODE) { exit $LASTEXITCODE } }
Invoke-Step ./build.ps1
Invoke-Step build/sss_harness.exe selftest
Invoke-Step python tools/benchmark/sssbench.py correctness --phase phase0 --variants 'orig,ref32'
Invoke-Step python tools/benchmark/sssbench.py correctness --phase phase1 --variants 'orig,ref32,mm4,mm8,mm16'
Invoke-Step python tools/benchmark/sssbench.py correctness --phase phase2 --variants 'orig,ref32,co8,co16'
Invoke-Step python tools/benchmark/phases.py hiz
Invoke-Step python tools/benchmark/phases.py adaptive
Invoke-Step python tools/benchmark/phases.py temporal
Invoke-Step python tools/benchmark/phase6.py correctness
Invoke-Step python tools/benchmark/phase6_1.py correctness
Invoke-Step build/sss_selection_test.exe build/shaders
Invoke-Step python tools/benchmark/phase7.py correctness
Invoke-Step python tools/benchmark/phase71.py parallel
Invoke-Step python tools/benchmark/phase71.py ownership
Invoke-Step python tools/benchmark/phase71.py jitter

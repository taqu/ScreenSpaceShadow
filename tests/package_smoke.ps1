# Run from anywhere inside an extracted package: checks the shader set, compiles every shipped
# permutation with only the .hlsl present, builds the package, runs the host tests and the example.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
function Fail($m) { Write-Host "FAIL: $m"; exit 1 }

$hlsl = @(Get-ChildItem $root -Recurse -File -Include *.hlsl, *.hlsli | Where-Object FullName -notlike "$root\build\*")
if ($hlsl.Count -ne 1 -or $hlsl[0].Name -ne 'ScreenSpaceShadows.hlsl') { Fail "expected exactly one shader source, found $($hlsl.Name)" }

$dxc = if ($env:VULKAN_SDK) { "$env:VULKAN_SDK\Bin\dxc.exe" } else { (Get-Command dxc).Source }
$iso = Join-Path ([IO.Path]::GetTempPath()) ("sss_iso_" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $iso | Out-Null
Copy-Item $hlsl[0].FullName $iso
$manifest = Get-Content "$root\release\compile_manifest.json" -Raw | ConvertFrom-Json
Push-Location $iso
foreach ($s in $manifest.shaders) {
    $a = @('-nologo', '-T', $s.profile, '-E', $manifest.entry) + $manifest.flags
    foreach ($d in $s.defines) { $a += @('-D', $d) }
    & $dxc @a -Fo $s.output ScreenSpaceShadows.hlsl
    if ($LASTEXITCODE) { Pop-Location; Fail "compile $($s.output)" }
}
$ErrorActionPreference = 'Continue'
foreach ($n in 11, 64, 96, 127, 129, 255) {
    & $dxc -nologo -T cs_6_6 -E main -D SSS_SAMPLE_COUNT=$n -Fo bad.cso ScreenSpaceShadows.hlsl 2>$null
    if (-not $LASTEXITCODE) { Pop-Location; Fail "sample count $n compiled" }
}
$ErrorActionPreference = 'Stop'
Pop-Location
Remove-Item $iso -Recurse -Force

powershell -NoProfile -ExecutionPolicy Bypass -File "$root\release\build.ps1"
if ($LASTEXITCODE) { Fail 'build or host tests' }

foreach ($run in @('--samples 60', '--samples 128', '--samples 256', '--samples 128 --original', '--samples 256 --original',
        '--samples 60 --owned', '--samples 256 --owned', '--samples 60 --light 0.4,7,2.7', '--samples 256 --light 0.4,7,2.7')) {
    $out = "$root\build\" + ($run -replace '[ ,.-]', '') + '.bmp'
    & "$root\build\sss_example.exe" @($run -split ' ') --debug --out $out
    if ($LASTEXITCODE) { Fail "example $run" }
}
& "$root\build\sss_example.exe" --samples 64 --out "$root\build\none.bmp"
if ($LASTEXITCODE -ne 2) { Fail 'sample count 64 was not rejected' }
Write-Host 'PACKAGE SMOKE TEST PASSED'

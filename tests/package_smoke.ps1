# Run from anywhere inside an extracted package: verifies the files against MANIFEST.json, compiles
# every shipped permutation with only the .hlsl present, builds the package, runs the host tests and
# the example with the D3D12 debug layer.
#   -Adapter NAME   adapter name substring (default: the high-performance adapter)
#   -NoOwned        the adapter has no 64-bit integers or a variable wave size: owned must be refused
param([string]$Adapter = '', [switch]$NoOwned)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
function Fail($m) { Write-Host "FAIL: $m"; exit 1 }
# .NET rather than Get-FileHash, which Windows PowerShell started from PowerShell 7 may not find.
function Sha($path) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($path))) -replace '-' }

if (Test-Path "$root\MANIFEST.json") {
    $package = Get-Content "$root\MANIFEST.json" -Raw | ConvertFrom-Json
    $listed = @($package.files.PSObject.Properties)
    foreach ($f in $listed) {
        $path = Join-Path $root $f.Name
        if (-not (Test-Path $path)) { Fail "missing $($f.Name)" }
        if ((Sha $path) -ne $f.Value) { Fail "checksum $($f.Name)" }
    }
    $present = @(Get-ChildItem $root -Recurse -File | Where-Object FullName -notlike "$root\build\*")
    if ($present.Count -ne $listed.Count + 1) { Fail "files not in the manifest: $($present.Count) present, $($listed.Count) listed" }
    Write-Host "manifest $($package.version): $($listed.Count) files verified"
}

$hlsl = @(Get-ChildItem $root -Recurse -File -Include *.hlsl, *.hlsli | Where-Object FullName -notlike "$root\build\*")
if ($hlsl.Count -ne 1 -or $hlsl[0].Name -ne 'ScreenSpaceShadows.hlsl') { Fail "expected exactly one shader source, found $($hlsl.Name)" }

# Compile in the Visual Studio developer shell, as release/build.ps1 does: it puts the Windows SDK's
# dxil.dll (the shader validator) ahead of any other one on PATH.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$dxc = if ($env:VULKAN_SDK) { "$env:VULKAN_SDK\Bin\dxc.exe" } else { (Get-Command dxc).Source }
& $dxc --version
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
Write-Host "isolated compile: $($manifest.shaders.Count) permutations"
$ErrorActionPreference = 'Continue'
foreach ($n in 11, 64, 96, 127, 129, 255, 257) {
    $text = & $dxc -nologo -T cs_6_6 -E main -D SSS_SAMPLE_COUNT=$n -Fo bad.cso ScreenSpaceShadows.hlsl 2>&1
    if (-not $LASTEXITCODE -or "$text" -notmatch 'SSS_SAMPLE_COUNT') { Pop-Location; Fail "sample count $n was not rejected by the shader" }
}
$ErrorActionPreference = 'Stop'
Pop-Location
Remove-Item $iso -Recurse -Force

powershell -NoProfile -ExecutionPolicy Bypass -File "$root\release\build.ps1"
if ($LASTEXITCODE) { Fail 'build or host tests' }

$select = if ($Adapter) { @('--adapter', $Adapter) } else { @() }
$w0 = '--light 0.4,7,2.7' # perpendicular to the view axis: parallel rays
$runs = @()
foreach ($n in 16, 32, 60, 128, 256) { $runs += "--samples $n", "--samples $n $w0" }
foreach ($n in 128, 256) { $runs += "--samples $n --original", "--samples $n --original $w0" }
foreach ($n in 16, 32, 60, 128, 256) { $runs += "--samples $n --owned" }
$runs += '--samples 128 --original --owned', '--samples 256 --original --owned'
$masks = @{}
foreach ($run in $runs) {
    $out = "$root\build\" + ($run -replace '[ ,.-]', '') + '.bmp'
    $log = & "$root\build\sss_example.exe" @($run -split ' ') @select --debug --out $out
    $code = $LASTEXITCODE
    $log | Write-Host
    if ($NoOwned -and $run -match '--owned') {
        if ($code -ne 2) { Fail "owned was not refused: $run" }
        continue
    }
    if ($code) { Fail "example $run" }
    if ("$log" -notmatch 'shadowed pixels: [1-9]') { Fail "no shadow in $run" }
    $masks[$run] = (Sha $out)
}
# One writer per pixel (parallel, owned): the min/max and original traversals give identical masks.
foreach ($n in 128, 256) {
    if ($masks["--samples $n $w0"] -ne $masks["--samples $n --original $w0"]) { Fail "parallel min/max differs at $n" }
    if (-not $NoOwned -and $masks["--samples $n --owned"] -ne $masks["--samples $n --original --owned"]) { Fail "owned min/max differs at $n" }
}
& "$root\build\sss_example.exe" --samples 64 @select --out "$root\build\none.bmp"
if ($LASTEXITCODE -ne 2) { Fail 'sample count 64 was not rejected' }
Write-Host 'PACKAGE SMOKE TEST PASSED'

# Compiles the frozen 0.1.0-rc.1 shader into build\shaders as the rc1 / rc1mm16 timing controls.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$dxc = "$env:VULKAN_SDK\Bin\dxc.exe"
$source = "$root\outputs\phase7_1\reference\ScreenSpaceShadows.rc1.hlsl"
foreach ($n in 16, 32, 60, 128, 256) {
    & $dxc -nologo -T cs_6_0 -E main -WX -O3 -D SSS_SAMPLE_COUNT=$n -Fo "$root\build\shaders\rc1_s$n.cso" $source
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
foreach ($n in 128, 256) {
    & $dxc -nologo -T cs_6_6 -E main -WX -O3 -D SSS_SAMPLE_COUNT=$n -D SSS_USE_MINMAX=1 -Fo "$root\build\shaders\rc1mm16_s$n.cso" $source
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}

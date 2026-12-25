# Configure and build the package with the newest Visual Studio toolset and Ninja, then run the
# host tests. Requires DXC (Vulkan SDK or -DDXC_EXECUTABLE=...).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
cmake -S $root -B "$root\build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build "$root\build"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
ctest --test-dir "$root\build" --output-on-failure
exit $LASTEXITCODE

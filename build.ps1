# Builds Parasite Client (client DLL, launcher, tests) and runs the gate tests.
#   .\build.ps1            Release build
#   .\build.ps1 -Debug     Debug build
#   .\build.ps1 -Rebuild   build everything from scratch (tools\release\make_release.ps1 uses this)
param([switch]$Debug, [switch]$Rebuild)

$ErrorActionPreference = 'Stop'
$config = if ($Debug) { 'Debug' } else { 'Release' }
$root = $PSScriptRoot

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'MSBuild not found. Install Visual Studio 2026 with "Desktop development with C++".' }

Write-Host "Building $config with $msbuild" -ForegroundColor Cyan
$target = if ($Rebuild) { @('-t:Rebuild', '-nodeReuse:false') } else { @() }
& $msbuild "$root\ParasiteClient.slnx" -p:Configuration=$config -p:Platform=x64 -m -nologo -v:minimal @target
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }

Write-Host 'Running gate tests' -ForegroundColor Cyan
& "$root\bin\$config\GateTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Gate tests failed' }

Write-Host "Done. Start bin\$config\ParasiteLauncher.exe" -ForegroundColor Green

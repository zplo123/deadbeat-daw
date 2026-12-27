# Builds Deadbeat and runs its tests. Usage: .\build.ps1 [-Run] [-Target DeadbeatTests]
param([switch]$Run, [string[]]$Target = @())
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio with the C++ workload was not found.' }

# Load the 64-bit compiler environment into this session
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
}
$tools = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
$env:PATH = "$tools\CMake\bin;$tools\Ninja;$env:PATH"

Push-Location $PSScriptRoot
try {
    cmake --preset release;         if ($LASTEXITCODE) { throw 'Configure failed.' }
    cmake --build --preset release $(if ($Target) { @("--target") + $Target }); if ($LASTEXITCODE) { throw 'Build failed.' }
    ctest --preset release -j 4;        if ($LASTEXITCODE) { throw 'Tests failed.' }
    $exe = "$env:USERPROFILE\.deadbeat-dev\build\Deadbeat_artefacts\Release\Deadbeat.exe"
    Write-Host "Built $exe"
    if ($Run) { Start-Process $exe }
} finally { Pop-Location }

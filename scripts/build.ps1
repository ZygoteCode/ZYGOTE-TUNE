<#
.SYNOPSIS
    Configures, builds and (optionally) tests ZYGOTE TUNE with MSVC + Ninja.

.EXAMPLE
    .\scripts\build.ps1                      # Release build + tests
    .\scripts\build.ps1 -Config Debug
    .\scripts\build.ps1 -Target zygote_tune_render,zygote_tune_tests -NoTests
#>
param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo')]
    [string] $Config = 'Release',
    [string[]] $Target = @(),
    [switch] $Clean,
    [switch] $NoTests,
    [switch] $Fresh
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# --- Locate Visual Studio (needs the C++ x64 toolset) -----------------------------------------
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: install Visual Studio with the C++ workload.' }
$vs = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio installation with the C++ x64 toolset was found.' }

$cmakeDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$ninjaDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
$vcvars   = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$cmake    = Join-Path $cmakeDir 'cmake.exe'
$ctest    = Join-Path $cmakeDir 'ctest.exe'
if (-not (Test-Path $cmake)) { $cmake = 'cmake'; $ctest = 'ctest' }

# --- Import the MSVC developer environment into this PowerShell session -------------------------
if (-not $env:VCToolsInstallDir) {
    cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
    }
}
$env:PATH = "$ninjaDir;$cmakeDir;$env:PATH"

$build = Join-Path $root ("build\" + $Config.ToLower())
if ($Clean -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }

$configureArgs = @('-S', $root, '-B', $build, '-G', 'Ninja', "-DCMAKE_BUILD_TYPE=$Config")
if ($Fresh) { $configureArgs += '--fresh' }
& $cmake @configureArgs
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }

$buildArgs = @('--build', $build, '--parallel')
if ($Target) { $buildArgs += @('--target') + ($Target -split ',') }
& $cmake @buildArgs
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }

if (-not $NoTests) {
    & $ctest --test-dir $build --output-on-failure --timeout 600
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
}
Write-Host "Build OK: $build"

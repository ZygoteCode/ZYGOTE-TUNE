<#
.SYNOPSIS
    Packages the Release build into distributable archives under dist/.

.DESCRIPTION
    Produces, for version X.Y.Z:
      ZYGOTE-TUNE-vX.Y.Z-windows-x64-VST3.zip        "ZYGOTE TUNE.vst3" bundle + LICENSE + notices + INSTALL.txt
      ZYGOTE-TUNE-vX.Y.Z-windows-x64-Standalone.zip  "ZYGOTE TUNE.exe" + LICENSE + notices + INSTALL.txt
      SHA256SUMS.txt
    The version is read from the top-level CMakeLists.txt and checked against the VST3 moduleinfo.json.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$cmake = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmake -notmatch 'VERSION\s+(\d+\.\d+\.\d+)') { throw 'Cannot read the project version from CMakeLists.txt' }
$version = $matches[1]

$art = Join-Path $root 'build\release\Source\ZygoteTune_artefacts\Release'
$vst3 = Join-Path $art 'VST3\ZYGOTE TUNE.vst3'
$exe = Join-Path $art 'Standalone\ZYGOTE TUNE.exe'
foreach ($p in @($vst3, $exe)) { if (-not (Test-Path $p)) { throw "Missing build artefact: $p (run scripts\build.ps1 first)" } }

$moduleInfo = Get-Content (Join-Path $vst3 'Contents\Resources\moduleinfo.json') -Raw
if ($moduleInfo -notmatch [regex]::Escape("""Version"": ""$version""")) { throw "moduleinfo.json does not report version $version" }

$dist = Join-Path $root 'dist'
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Path $dist | Out-Null

$install = @"
ZYGOTE TUNE $version - vocal pitch intelligence and correction engine
https://github.com/ZygoteCode/ZYGOTE-TUNE

VST3 installation (Windows 10/11 x64)
1. Copy the whole "ZYGOTE TUNE.vst3" folder to
   C:\Program Files\Common Files\VST3\
   (administrator rights are required for that folder).
2. Rescan plug-ins in your host. The plug-in appears as "ZYGOTE TUNE" by "ZygoteCode",
   category Fx | Pitch Shift.

Standalone
Run "ZYGOTE TUNE.exe" and choose the audio device in its settings.

Notes
- See the README and CHANGELOG on GitHub for features, measured results and known limitations.
- The binaries are not code-signed. No Visual C++ redistributable is required.
- Licence: GNU Affero General Public License v3.0 (LICENSE). The complete corresponding source code
  is available at https://github.com/ZygoteCode/ZYGOTE-TUNE (tag v$version).
  Third-party components: THIRD_PARTY_NOTICES.md.
"@

function New-Package ([string]$name, [string[]]$items) {
    $stage = Join-Path $dist "stage-$name"
    New-Item -ItemType Directory -Path $stage | Out-Null
    foreach ($i in $items) { Copy-Item -Recurse -Path $i -Destination $stage }
    Copy-Item (Join-Path $root 'LICENSE') $stage
    Copy-Item (Join-Path $root 'THIRD_PARTY_NOTICES.md') $stage
    Set-Content -Path (Join-Path $stage 'INSTALL.txt') -Value $install -Encoding ascii
    $zip = Join-Path $dist "ZYGOTE-TUNE-v$version-windows-x64-$name.zip"
    # bsdtar (tar.exe, built into Windows 10/11) writes standard '/' separators; Compress-Archive and
    # ZipFile in Windows PowerShell 5.1 (.NET Framework) write '\', which is not ZIP-conformant.
    $names = @(Get-ChildItem $stage | ForEach-Object { $_.Name })
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $stage @names
    if ($LASTEXITCODE -ne 0) { throw "tar failed for $zip" }
    Remove-Item -Recurse -Force $stage
    return $zip
}

$zips = @(
    (New-Package 'VST3' @($vst3)),
    (New-Package 'Standalone' @($exe))
)

$sums = foreach ($z in $zips) { '{0}  {1}' -f (Get-FileHash -Algorithm SHA256 $z).Hash.ToLower(), (Split-Path -Leaf $z) }
[IO.File]::WriteAllText((Join-Path $dist 'SHA256SUMS.txt'), ($sums -join "`n") + "`n") # Unix line ends: sha256sum -c reads it

Write-Host "Packaged ZYGOTE TUNE ${version}:"
Get-ChildItem $dist | ForEach-Object { '{0,-52} {1,10:N0} bytes' -f $_.Name, $_.Length }

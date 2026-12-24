<#
.SYNOPSIS
    Downloads the evaluation datasets of the real-recording pitch benchmark into Research/Datasets/<name>/.

.DESCRIPTION
    Research/Datasets/ is gitignored: the recordings are never committed. Each archive is downloaded
    into its own new folder, its SHA-256 is recorded in <name>/SHA256SUMS.txt (and compared with the
    checksum published by the source), then it is extracted into <name>/extracted/ with a path check
    on every entry (entries that would land outside that folder are refused).

    Name      Source                                                                          Size                     Licence
    --------  ------------------------------------------------------------------------------  -----------------------  ------------------------------------------
    vocadito  https://zenodo.org/records/5578807/files/vocadito.zip                           58,492,257 bytes         CC BY 4.0
              Zenodo record 5578807 (latest version, concept DOI 10.5281/zenodo.5557944).
              R. M. Bittner, K. Pasalo, J. J. Bosch, G. Meseguer-Brocal, D. Rubinstein,
              "vocadito: A dataset of solo vocals with f0, note, and lyric annotations", 2021.
              40 solo monophonic singing excerpts, 7 languages, frame-level F0 annotations.
    PTDB-TUG  https://www2.spsc.tugraz.at/databases/PTDB-TUG/SPEECH_DATA_ZIPPED.zip          4,217,094,594 bytes      ODbL 1.0 (database), DbCL 1.0 (contents)
              plus DOCUMENTATION/ (technical report, speaker profiles, recording protocol, prompts).
              Official page: https://www.spsc.tugraz.at/databases-and-tools/ptdb-tug-pitch-tracking-database-from-graz-university-of-technology.html
              G. Pirker, M. Wohlmayr, S. Petrik, F. Pernkopf, "A Pitch Tracking Corpus with
              Evaluation on Multipitch Tracking Scenario", Interspeech 2011, pp. 1509-1512.
              20 native English speakers (10 female, 10 male), 4720 TIMIT sentences, 48 kHz microphone
              and laryngograph signals, reference pitch (RAPT on the laryngograph signal).
    VocalSet  https://zenodo.org/records/1442513/files/VocalSet11.zip                         2,077,243,579 bytes      CC BY 4.0
              Zenodo record 1442513 (version 1.2, DOI 10.5281/zenodo.1442513); VocalSet11.zip is the
              version 1.1 archive (organised by singer) kept in that record. The other file of the
              record, VocalSet1-2.zip (5,991,573,193 bytes), holds the same recordings in three
              organisations (by singer, technique and vowel); it exceeds the ~5 GB budget and is NOT
              downloaded. J. Wilkins, P. Seetharaman, A. Wahl, B. Pardo, "VocalSet: A Singing Voice
              Dataset", ISMIR 2018. 20 professional singers, 17 techniques, 10.1 h, no F0 annotations.
    PDMX      https://zenodo.org/records/15571083 : mid.tar.gz and PDMX.csv                   439,794,946 bytes        CC BY 4.0
              Version 9 (2025-06-01, DOI 10.5281/zenodo.15571083); the other files of the record (PDF, MusicXML,
              JSON) are NOT downloaded. P. Long, Z. Novack, T. Berg-Kirkpatrick, J. McAuley, "PDMX: A Large-Scale
              Public Domain MusicXML Dataset for Symbolic Music Processing", ICASSP 2025 (arXiv 2409.10831). Scores that
              their authors put in the public domain; the bank of melodies for the networks (ML/zt_ml/corpus.py) takes only
              those without a licence conflict. Never extracted: the archive is read in place.
    Belyk2018 https://zenodo.org/records/5001716 : xaa, xab, xac, xad, Experiment.zip         3,450,336,291 bytes      CC0 1.0
              M. Belyk, J. F. Johnson, S. A. Kotz, "Poor neuro-motor tuning of the human larynx: a comparison of sung and
              whistled pitch imitation", Royal Society Open Science 5, 2018. People imitating simple melodies that are known:
              how real, untrained singers miss notes.
    Dai2015   https://figshare.com/articles/_/1482221 (version 7), 118 files                  288.8 MB                 none stated on the page
              J. Dai, M. Mauch, S. Dixon, "Analysis of Intonation Trajectories in Solo Singing", ISMIR 2015. 39 singers,
              one song three times. Used for measurements only.

    Licences were checked on the official pages on 2026-12-20 (Zenodo record metadata: cc-by-4.0;
    SPSC page: "made available under the Open Database License" with individual contents under the
    "Database Contents License"). Cite the papers above when publishing results.

    Downloaded files are untrusted data: nothing inside them is ever executed. The benchmark reads
    them only with Python in isolated mode (python -I), from scripts kept outside these folders.

.PARAMETER Only
    Datasets to fetch: vocadito, ptdb-tug, vocalset (default: these three, the recordings of the benchmarks); only when asked for: pdmx
    (melodies for the networks), belyk and dai (untrained singers, known melodies).

.PARAMETER SkipExtract
    Download and verify only.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\fetch_datasets.ps1 -Only vocadito
#>
param(
    [string[]] $Only = @('vocadito', 'ptdb-tug', 'vocalset'),
    [switch] $SkipExtract
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
$datasets = Join-Path $root 'Research\Datasets'

$catalogue = @(
    @{
        Key = 'vocadito'; Folder = 'vocadito'; Licence = 'CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)'
        Files = @(
            @{ Url = 'https://zenodo.org/records/5578807/files/vocadito.zip?download=1'; Name = 'vocadito.zip'; Size = 58492257
               Md5 = 'dea40fd18f14d899643c4ba221b33a46'; Extract = $true }
        )
    },
    @{
        Key = 'ptdb-tug'; Folder = 'PTDB-TUG'; Licence = 'ODbL 1.0 (http://opendatacommons.org/licenses/odbl/1.0/) + DbCL 1.0 (http://opendatacommons.org/licenses/dbcl/1.0/)'
        Files = @(
            @{ Url = 'https://www2.spsc.tugraz.at/databases/PTDB-TUG/SPEECH_DATA_ZIPPED.zip'; Name = 'SPEECH_DATA_ZIPPED.zip'; Size = 4217094594
               Md5 = 'e590798aa0befaf7b458d3c38cda4030'; Sha1 = 'f1d40b7fdb8a949f834684172a5523726e077497'; Extract = $true },
            @{ Url = 'https://www2.spsc.tugraz.at/databases/PTDB-TUG/DOCUMENTATION/PTDB-TUG_REPORT.pdf'; Name = 'DOCUMENTATION\PTDB-TUG_REPORT.pdf' },
            @{ Url = 'https://www2.spsc.tugraz.at/databases/PTDB-TUG/DOCUMENTATION/InterSpeech2011Master.pdf'; Name = 'DOCUMENTATION\InterSpeech2011Master.pdf' },
            @{ Url = 'https://www2.spsc.tugraz.at/databases/PTDB-TUG/DOCUMENTATION/RECORDING-PROTOCOL.txt'; Name = 'DOCUMENTATION\RECORDING-PROTOCOL.txt' },
            @{ Url = 'https://www2.spsc.tugraz.at/databases/PTDB-TUG/DOCUMENTATION/SPEAKER-PROFILES.txt'; Name = 'DOCUMENTATION\SPEAKER-PROFILES.txt' },
            @{ Url = 'https://www2.spsc.tugraz.at/databases/PTDB-TUG/DOCUMENTATION/TIMIT-PROMPTS.txt'; Name = 'DOCUMENTATION\TIMIT-PROMPTS.txt' }
        )
    },
    @{
        Key = 'vocalset'; Folder = 'VocalSet'; Licence = 'CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)'
        Files = @(
            @{ Url = 'https://zenodo.org/records/1442513/files/VocalSet11.zip?download=1'; Name = 'VocalSet11.zip'; Size = 2077243579
               Md5 = '0c09396242f946e7111ad7d8fc649b81'; Extract = $true }
        )
    },
    @{
        Key = 'pdmx'; Folder = 'PDMX'; Licence = 'CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/); the scores themselves: public domain or CC0'
        Files = @(
            @{ Url = 'https://zenodo.org/records/15571083/files/PDMX.csv?download=1'; Name = 'PDMX.csv'; Size = 225399738
               Md5 = '30392ccf38bb63ce70e7afae70f9c88c'; Extract = $false },
            @{ Url = 'https://zenodo.org/records/15571083/files/mid.tar.gz?download=1'; Name = 'mid.tar.gz'; Size = 214395208
               Md5 = 'd920a21b2fcd99a56d9c381b39debbb2'; Extract = $false }
        )
    },
    @{
        Key = 'belyk'; Folder = 'Belyk2018'; Licence = 'CC0 1.0 (https://creativecommons.org/publicdomain/zero/1.0/)'
        Files = @(
            @{ Url = 'https://zenodo.org/records/5001716/files/xaa?download=1'; Name = 'xaa'; Size = 1047527424
               Md5 = '17cfee0c1eebfd93d5c14a10a4cdb1de'; Extract = $false },
            @{ Url = 'https://zenodo.org/records/5001716/files/xab?download=1'; Name = 'xab'; Size = 1047527424
               Md5 = '7c2a2dc1c0b5e04311cf74590206071a'; Extract = $false },
            @{ Url = 'https://zenodo.org/records/5001716/files/xac?download=1'; Name = 'xac'; Size = 1047527424
               Md5 = '14b3ed50aeefe1ad22b3add8ec6eb07c'; Extract = $false },
            @{ Url = 'https://zenodo.org/records/5001716/files/xad?download=1'; Name = 'xad'; Size = 130147191
               Md5 = 'f2498b6cdb9b88c9beca416d73ab403b'; Extract = $false },
            @{ Url = 'https://zenodo.org/records/5001716/files/Experiment.zip?download=1'; Name = 'Experiment.zip'; Size = 177606828
               Md5 = 'fb523612b7ab3d7e8ca14cb516de0b12'; Extract = $false }
        )
    },
    @{
        Key = 'dai'; Folder = 'Dai2015'; Licence = 'none stated on the page (field empty on 2026-12-24): measured here, never redistributed'
        Figshare = '1482221/versions/7'
        Files = @()
    }
)

function Get-Download([string] $url, [string] $path, $expectedSize) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
    if ((Test-Path $path) -and (($expectedSize -and (Get-Item $path).Length -eq $expectedSize) -or (-not $expectedSize -and (Get-Item $path).Length -gt 0))) {
        Write-Host "  already complete: $path"
        return
    }
    for ($attempt = 1; $attempt -le 20; ++$attempt) {
        # -C - resumes a partial file; --fail turns HTTP errors into a non-zero exit code.
        & curl.exe --location --fail --silent --show-error --retry 5 --retry-delay 10 --connect-timeout 60 `
            --speed-limit 1024 --speed-time 120 -C - --output $path $url
        $code = $LASTEXITCODE
        $len = if (Test-Path $path) { (Get-Item $path).Length } else { 0 }
        if ($code -eq 0 -and (-not $expectedSize -or $len -eq $expectedSize)) { return }
        Write-Host "  attempt $attempt ended with curl exit code $code at $len bytes; resuming"
        Start-Sleep -Seconds 15
    }
    throw "download failed: $url"
}

function Expand-ZipSafely([string] $archive, [string] $dest) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    $destFull = [System.IO.Path]::GetFullPath($dest).TrimEnd('\') + '\'
    $zip = [System.IO.Compression.ZipFile]::OpenRead($archive)
    try {
        $count = 0
        foreach ($e in $zip.Entries) {
            $target = [System.IO.Path]::GetFullPath([System.IO.Path]::Combine($destFull, $e.FullName))
            if (-not $target.StartsWith($destFull, [System.StringComparison]::OrdinalIgnoreCase)) {
                throw "refusing archive entry outside the destination: $($e.FullName)"
            }
            if ($e.FullName.EndsWith('/') -or $e.FullName.EndsWith('\')) {
                New-Item -ItemType Directory -Force -Path $target | Out-Null
                continue
            }
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, $target, $true)
            ++$count
        }
        Write-Host "  extracted $count files into $dest"
    }
    finally {
        $zip.Dispose()
    }
}

foreach ($d in $catalogue) {
    if ($Only -notcontains $d.Key) { continue }
    $folder = Join-Path $datasets $d.Folder
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Write-Host "== $($d.Folder)  [$($d.Licence)]"
    if ($d.Figshare) { # one file for every take: names, sizes and MD5 from the record of that version
        $record = Invoke-RestMethod -Uri "https://api.figshare.com/v2/articles/$($d.Figshare)"
        $d.Files = @($record.files | ForEach-Object {
            if ($_.name -notmatch '^[\w.\- ]+$') { throw "unexpected file name: $($_.name)" }
            @{ Url = $_.download_url; Name = $_.name; Size = $_.size; Md5 = $_.computed_md5; Extract = $false }
        })
    }
    $sums = @()
    $source = @("dataset: $($d.Folder)", "licence: $($d.Licence)", "fetched: $((Get-Date).ToString('s'))")
    foreach ($f in $d.Files) {
        $path = Join-Path $folder $f.Name
        Write-Host "  downloading $($f.Url)"
        Get-Download $f.Url $path $f.Size
        $len = (Get-Item $path).Length
        $sha256 = (Get-FileHash -Algorithm SHA256 -Path $path).Hash.ToLowerInvariant()
        if ($f.Md5) {
            $md5 = (Get-FileHash -Algorithm MD5 -Path $path).Hash.ToLowerInvariant()
            if ($md5 -ne $f.Md5) { throw "MD5 mismatch for $($f.Name): $md5, published $($f.Md5)" }
            Write-Host "  MD5 matches the published value ($md5)"
        }
        if ($f.Sha1) {
            $sha1 = (Get-FileHash -Algorithm SHA1 -Path $path).Hash.ToLowerInvariant()
            if ($sha1 -ne $f.Sha1) { throw "SHA-1 mismatch for $($f.Name): $sha1, published $($f.Sha1)" }
            Write-Host "  SHA-1 matches the published value ($sha1)"
        }
        Write-Host "  $($f.Name): $len bytes, SHA-256 $sha256"
        $sums += "$sha256  $($f.Name -replace '\\', '/')"
        $source += "file: $($f.Name -replace '\\', '/')  url: $($f.Url)  bytes: $len  sha256: $sha256"
        if ($f.Extract -and -not $SkipExtract) {
            Expand-ZipSafely $path (Join-Path $folder 'extracted')
        }
    }
    Set-Content -Path (Join-Path $folder 'SHA256SUMS.txt') -Value $sums -Encoding ascii
    Set-Content -Path (Join-Path $folder 'SOURCE.txt') -Value $source -Encoding ascii
}
Write-Host 'Datasets ready.'

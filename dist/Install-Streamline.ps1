# Starlight: puts the NVIDIA Streamline files that Ray Reconstruction needs into your Starfield folder.
# It downloads NVIDIA's own release from github.com/NVIDIA-RTX/Streamline (about 280 MB), checks it, backs up the
# files it replaces, and copies the new ones next to Starfield.exe. Nothing else is changed.
#
#   powershell -ExecutionPolicy Bypass -File .\Install-Streamline.ps1
#   ... -GameFolder "D:\Games\Starfield"     if the game isn't found
#   ... -Zip "C:\...\streamline-sdk-v2.14.16.zip"     if you already downloaded it
#   ... -Restore                              puts your old files back
param(
    [string]$GameFolder,
    [string]$Zip,
    [switch]$Restore
)
$ErrorActionPreference = 'Stop'

$url    = 'https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip'
$sha256 = '32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b'
# Always installed. Any other sl.*.dll already in the game folder is updated too: a mixed set crashes at start-up.
$wanted = 'sl.interposer.dll', 'sl.common.dll', 'sl.dlss.dll', 'sl.dlss_d.dll', 'sl.dlss_g.dll', 'sl.reflex.dll', 'sl.pcl.dll', 'nvngx_dlssd.dll'

function Find-Game {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { return $null }
    $libraries = @($steam)
    $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
    if (Test-Path -LiteralPath $vdf) {
        $libraries += Select-String -LiteralPath $vdf -Pattern '"path"\s+"([^"]+)"' |
            ForEach-Object { $_.Matches[0].Groups[1].Value -replace '\\\\', '\' }
    }
    foreach ($library in $libraries) {
        $game = Join-Path $library 'steamapps\common\Starfield'
        if (Test-Path -LiteralPath (Join-Path $game 'Starfield.exe')) { return $game }
    }
    return $null
}

if (-not $GameFolder) { $GameFolder = Find-Game }
if (-not $GameFolder -or -not (Test-Path -LiteralPath (Join-Path $GameFolder 'Starfield.exe'))) {
    throw 'Starfield.exe not found. Run again with -GameFolder "<the folder that holds Starfield.exe>".'
}
if (Get-Process -Name Starfield -ErrorAction SilentlyContinue) { throw 'Close Starfield first.' }
$backup = Join-Path $GameFolder 'Starlight Streamline backup'
$added = Join-Path $backup 'added.txt'
Write-Host "Game folder: $GameFolder"

if ($Restore) {
    if (-not (Test-Path -LiteralPath $backup)) { throw 'There is no backup to restore.' }
    if (Test-Path -LiteralPath $added) {
        foreach ($name in Get-Content -LiteralPath $added) {
            $file = Join-Path $GameFolder $name
            if ($name -and (Test-Path -LiteralPath $file)) { Remove-Item -LiteralPath $file }
        }
    }
    Get-ChildItem -LiteralPath $backup -Filter '*.dll' | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $GameFolder -Force }
    Remove-Item -LiteralPath $backup -Recurse
    Write-Host 'Your old files are back.'
    return
}

$work = Join-Path ([IO.Path]::GetTempPath()) ('StarlightStreamline_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    if (-not $Zip) {
        $Zip = Join-Path $work 'streamline.zip'
        Write-Host 'Downloading NVIDIA Streamline 2.14.16 (about 280 MB)...'
        $ProgressPreference = 'SilentlyContinue'
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri $url -OutFile $Zip -UseBasicParsing
    }
    if ((Get-FileHash -LiteralPath $Zip -Algorithm SHA256).Hash -ne $sha256) {
        throw 'The zip is not NVIDIA''s 2.14.16 release (fingerprint differs). Nothing was changed.'
    }

    $names = @($wanted) + @(Get-ChildItem -LiteralPath $GameFolder -Filter 'sl.*.dll' | ForEach-Object Name) | Sort-Object -Unique
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $Zip).Path)
    try {
        $found = @()
        foreach ($name in $names) {
            # the release files, not the developer builds in bin/x64/development
            $entry = $archive.Entries | Where-Object { ($_.FullName -replace '\\', '/') -match ('(^|/)bin/x64/' + [regex]::Escape($name) + '$') } | Select-Object -First 1
            if ($entry) {
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $work $name), $true)
                $found += $name
            }
            elseif ($wanted -contains $name) { throw "$name is not in the zip. Nothing was changed." }
            else { Write-Warning "$name is in your game folder but not in the release; left as it is." }
        }
    }
    finally { $archive.Dispose() }

    foreach ($name in $found) {
        $signature = Get-AuthenticodeSignature -LiteralPath (Join-Path $work $name)
        if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'NVIDIA') {
            throw "$name is not signed by NVIDIA. Nothing was changed."
        }
    }

    # The first run's backup is kept: running again never overwrites your original files.
    if (-not (Test-Path -LiteralPath $backup)) {
        New-Item -ItemType Directory -Path $backup | Out-Null
        $new = @()
        foreach ($name in $found) {
            $old = Join-Path $GameFolder $name
            if (Test-Path -LiteralPath $old) { Copy-Item -LiteralPath $old -Destination $backup }
            else { $new += $name }
        }
        Set-Content -LiteralPath $added -Value $new -Encoding utf8
    }
    foreach ($name in $found) { Copy-Item -LiteralPath (Join-Path $work $name) -Destination $GameFolder -Force }
    Write-Host "Done: $($found.Count) files installed. Your old files are in '$backup' (-Restore puts them back)."
}
finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

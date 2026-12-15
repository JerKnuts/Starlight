# Starlight log collector (shipped in the tester zip). Copies the logs, removes the Windows user name from file paths,
# and puts one zip on the Desktop. Nothing is sent anywhere.
param([string]$OutDir = [Environment]::GetFolderPath('Desktop'))
$ErrorActionPreference = 'Stop'
$sfse = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Starfield\SFSE'
$logs = Join-Path $sfse 'Logs'
$files = @()
$files += Get-ChildItem -Path $logs -Filter 'Starlight*.log' -File -ErrorAction SilentlyContinue
$files += Get-ChildItem -Path (Join-Path $logs 'Starlight Logs') -Filter '*.log' -File -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 20
# crash logs from the last week, if a crash logger is installed
$files += @(Get-ChildItem -Path (Join-Path $sfse 'Crashlogs'), $logs -Filter '*crash*' -File -ErrorAction SilentlyContinue) |
    Where-Object { $_.LastWriteTime -gt (Get-Date).AddDays(-7) } | Sort-Object LastWriteTime -Descending | Select-Object -First 5
# benchmark results (one results.csv per run, renamed after its folder)
$bench = @(Get-ChildItem -Path (Join-Path $logs 'Starlight Logs') -Directory -Filter 'Bench *' -ErrorAction SilentlyContinue |
    Sort-Object Name -Descending | Select-Object -First 10)
if (-not $files) { Write-Host "No Starlight logs found in $logs"; exit 1 }
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('StarlightLogs_' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp | Out-Null
foreach ($f in $files) {
    try {
        $stream = [IO.File]::Open($f.FullName, 'Open', 'Read', 'ReadWrite')
        $text = (New-Object IO.StreamReader($stream)).ReadToEnd()
        $stream.Dispose()
    } catch { Write-Host "Skipped $($f.Name): $($_.Exception.Message)"; continue }
    $text = $text -replace '(?i)([\\/]+Users[\\/]+)[^\\/\r\n"'']+', '$1<user>'
    [IO.File]::WriteAllText((Join-Path $tmp $f.Name), $text)
}
foreach ($b in $bench) {
    foreach ($name in 'results.csv', 'info.txt') {
        $file = Join-Path $b.FullName $name
        if (Test-Path $file) { Copy-Item $file (Join-Path $tmp ($b.Name + ' ' + $name)) }
    }
}
$zip = Join-Path $OutDir ('Starlight logs ' + (Get-Date -Format 'yyyy-MM-dd HH.mm') + '.zip')
Compress-Archive -Path (Join-Path $tmp '*') -DestinationPath $zip -Force
Remove-Item -Path $tmp -Recurse -Force
Write-Host "Done. Send this file: $zip"

<#
.SYNOPSIS
  Завантажує останню зібрану версію DMU з GitHub Releases (без компіляції) і запускає її в portable-режимі.
  Оновлення зберігає ваші дані (папку data).

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\scripts\Get-DMU.ps1 -Repo ваш-логін/dmu-browser
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][ValidatePattern('^[\w.-]+/[\w.-]+$')][string]$Repo,
    [string]$InstallDirectory = (Join-Path $env:LOCALAPPDATA "DMU-Portable"),
    [switch]$NoLaunch
)

$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$headers = @{ "User-Agent" = "DMU-Get" }

# Остання збірка (включно з prerelease), бо автоматичні збірки позначаються як prerelease.
$releases = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases?per_page=10" -Headers $headers
$release = $releases | Select-Object -First 1
if (-not $release) { throw "У репозиторії $Repo немає релізів. Репозиторій має бути публічним, а збірка завершеною." }

$zipAsset = $release.assets | Where-Object { $_.name -like "DMU-Browser-*-portable-x64.zip" } | Select-Object -First 1
$sumAsset = $release.assets | Where-Object { $_.name -eq "SHA256SUMS.txt" } | Select-Object -First 1
if (-not $zipAsset) { throw "У релізі $($release.tag_name) немає portable-архіву." }

$work = Join-Path ([IO.Path]::GetTempPath()) ("dmu-get-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    $zip = Join-Path $work $zipAsset.name
    Write-Host "Завантаження $($zipAsset.name) ($($release.tag_name))..."
    Invoke-WebRequest -Uri $zipAsset.browser_download_url -OutFile $zip -UseBasicParsing

    if ($sumAsset) {
        $sums = Join-Path $work "SHA256SUMS.txt"
        Invoke-WebRequest -Uri $sumAsset.browser_download_url -OutFile $sums -UseBasicParsing
        $line = Select-String -LiteralPath $sums -Pattern ([regex]::Escape($zipAsset.name)) | Select-Object -First 1
        if (-not $line) { throw "У SHA256SUMS.txt немає запису для $($zipAsset.name)" }
        $expected = ($line.Line -split '\s+')[0].ToLowerInvariant()
        $actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($expected -ne $actual) { throw "SHA-256 не збігається: файл пошкоджено або підмінено." }
        Write-Host "SHA-256 перевірено."
    } else {
        Write-Warning "SHA256SUMS.txt відсутній у релізі: цілісність не перевірено."
    }

    $unpack = Join-Path $work "unpack"
    Expand-Archive -LiteralPath $zip -DestinationPath $unpack -Force
    New-Item -ItemType Directory -Path $InstallDirectory -Force | Out-Null
    # Копіювання поверх: папка data (профіль, закладки, паролі) не зачіпається.
    Copy-Item -Path (Join-Path $unpack "DMU\*") -Destination $InstallDirectory -Recurse -Force
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "Готово: $InstallDirectory"
if (-not $NoLaunch) { Start-Process -FilePath (Join-Path $InstallDirectory "DMU.exe") }

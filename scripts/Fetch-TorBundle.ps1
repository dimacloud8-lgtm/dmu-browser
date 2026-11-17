<#
.SYNOPSIS
  Завантажує офіційний Tor Expert Bundle (Windows x86_64), перевіряє SHA-256 та розпаковує в каталог tor\.
  Підписи GPG тут не перевіряються: для релізу перевірте їх окремо.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+(\.\d+)?$')][string]$Version,
    [Parameter(Mandatory = $true)][string]$Destination
)

$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$name = "tor-expert-bundle-windows-x86_64-$Version.tar.gz"
$bases = @(
    "https://archive.torproject.org/tor-package-archive/torbrowser/$Version",
    "https://dist.torproject.org/torbrowser/$Version"
)

$work = Join-Path ([IO.Path]::GetTempPath()) ("dmu-tor-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    $archive = Join-Path $work $name
    $sums = Join-Path $work "sha256sums.txt"
    $ok = $false
    foreach ($base in $bases) {
        try {
            Invoke-WebRequest -Uri "$base/$name" -OutFile $archive -UseBasicParsing
            Invoke-WebRequest -Uri "$base/sha256sums-signed-build.txt" -OutFile $sums -UseBasicParsing
            $ok = $true
            break
        } catch {
            Write-Warning "Недоступно: $base ($($_.Exception.Message))"
        }
    }
    if (-not $ok) { throw "Не вдалося завантажити $name" }

    $line = Select-String -LiteralPath $sums -Pattern ([regex]::Escape($name)) | Select-Object -First 1
    if (-not $line) { throw "У sha256sums немає запису для $name" }
    $expected = ($line.Line -split '\s+')[0].ToLowerInvariant()
    $actual = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($expected -ne $actual) { throw "SHA-256 не збігається ($actual != $expected)" }

    $unpack = Join-Path $work "unpack"
    New-Item -ItemType Directory -Path $unpack | Out-Null
    & tar.exe -xzf $archive -C $unpack
    if ($LASTEXITCODE -ne 0) { throw "tar.exe не зміг розпакувати архів" }

    $torExe = Get-ChildItem -Path $unpack -Recurse -Filter "tor.exe" | Select-Object -First 1
    if (-not $torExe) { throw "tor.exe не знайдено в архіві" }

    if (Test-Path -LiteralPath $Destination) { Remove-Item -LiteralPath $Destination -Recurse -Force }
    New-Item -ItemType Directory -Path $Destination | Out-Null
    # <bundle>\tor\* -> tor\ ; <bundle>\data\* -> tor\data\
    $bundleRoot = Split-Path -Parent (Split-Path -Parent $torExe.FullName)
    Copy-Item -Path (Join-Path $torExe.DirectoryName "*") -Destination $Destination -Recurse -Force
    $data = Join-Path $bundleRoot "data"
    if (Test-Path -LiteralPath $data) {
        Copy-Item -Path $data -Destination (Join-Path $Destination "data") -Recurse -Force
    }
    Write-Host "Tor $Version додано в $Destination (SHA-256 перевірено)."
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

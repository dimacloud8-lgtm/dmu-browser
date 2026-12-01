<#
  Збирає DMU Legacy та пакує у zip.
  Приклади:
    .\Build-Legacy.ps1 -Target win7 -Arch x64
    .\Build-Legacy.ps1 -Target xp   -Arch x86
  Потрібно: Visual Studio 2022 (C++), CMake, 7-Zip. Для -Target xp: компоненти "MSVC v141 build tools" і
  "C++ Windows XP Support for VS 2017 (v141) tools".
#>
param(
  [ValidateSet('win7', 'xp')][string]$Target = 'win7',
  [ValidateSet('x86', 'x64')][string]$Arch = 'x86',
  [string]$CefRoot = '',
  [string]$OutDir = ''
)
$ErrorActionPreference = 'Stop'
$legacy = Split-Path -Parent $PSScriptRoot
$repo = Split-Path -Parent $legacy
$version = (Get-Content (Join-Path $repo 'VERSION') -TotalCount 1).Trim()
$plat = if ($Arch -eq 'x86') { 'windows32' } else { 'windows64' }
if (-not $OutDir) { $OutDir = Join-Path $legacy 'dist' }
New-Item -Force -ItemType Directory $OutDir | Out-Null

function Download-First([string[]]$urls, [string]$file) {
  foreach ($u in $urls) {
    try { Write-Host "Завантаження $u"; Invoke-WebRequest -Uri $u -OutFile $file -UseBasicParsing; if ((Get-Item $file).Length -gt 1MB) { return } }
    catch { Write-Warning "Не вдалося: $u ($($_.Exception.Message))" }
  }
  throw "Не вдалося завантажити CEF з жодного джерела. Завантажте вручну та вкажіть -CefRoot."
}

if (-not $CefRoot) {
  $work = Join-Path $legacy "build/cef-$Target-$Arch"
  New-Item -Force -ItemType Directory $work | Out-Null
  if ($Target -eq 'win7') {
    $name = "cef_binary_109.1.18+gf1c41e4+chromium-109.0.5414.120_$plat"
    $url = 'https://cef-builds.spotifycdn.com/' + $name.Replace('+', '%2B') + '.tar.bz2'
    $archive = Join-Path $work 'cef.tar.bz2'
    Download-First @($url) $archive
    & 7z x $archive "-o$work" -y | Out-Null
    & 7z x (Join-Path $work 'cef.tar') "-o$work" -y | Out-Null
  } else {
    # CEF 49 (3.2623.1401) знято з офіційних збірок; використовуємо дзеркала prebuilt-архівів cefpython (лише Release).
    $name = "cef_binary_3.2623.1401.gb90a3be_$plat"
    $urls = @(
      "https://github.com/cztomczak/cefpython/releases/download/v49-upstream/$name.zip",
      "https://downloads.sourceforge.net/project/cef-python.mirror/v49-upstream/$name.zip")
    $archive = Join-Path $work 'cef.zip'
    Download-First $urls $archive
    Expand-Archive -Path $archive -DestinationPath $work -Force
  }
  $hash = (Get-FileHash $archive -Algorithm SHA256).Hash
  Write-Host "SHA-256 архіву CEF: $hash"
  $CefRoot = (Get-ChildItem $work -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'cmake/FindCEF.cmake') } | Select-Object -First 1).FullName
  if (-not $CefRoot) { throw "У $work не знайдено CEF (cmake/FindCEF.cmake)." }
}
Write-Host "CEF_ROOT = $CefRoot"

$bd = Join-Path $legacy "build/$Target-$Arch"
$cmakeArgs = @('-S', $legacy, '-B', $bd, '-G', 'Visual Studio 17 2022', '-A', $(if ($Arch -eq 'x86') { 'Win32' } else { 'x64' }), "-DCEF_ROOT=$CefRoot")
if ($Target -eq 'xp') { $cmakeArgs += @('-T', 'v141_xp', '-DDMU_TARGET_XP=ON') }
& cmake @cmakeArgs; if ($LASTEXITCODE) { throw 'cmake configure failed' }
& cmake --build $bd --config Release --parallel; if ($LASTEXITCODE) { throw 'build failed' }
& ctest --test-dir $bd -C Release --output-on-failure; if ($LASTEXITCODE) { throw 'tests failed' }

$rel = Join-Path $bd 'Release'
$exe = Join-Path $rel 'DMU-Legacy.exe'
if (-not (Test-Path $exe)) { throw "Не знайдено $exe" }

# Перевірка мінімальної версії ОС у заголовку PE (XP = 5.1 для x86, 5.2 для x64)
$b = [IO.File]::ReadAllBytes($exe)
$pe = [BitConverter]::ToInt32($b, 0x3C)
$maj = [BitConverter]::ToUInt16($b, $pe + 24 + 48); $min = [BitConverter]::ToUInt16($b, $pe + 24 + 50)
Write-Host "Мінімальна версія підсистеми в exe: $maj.$min"
if ($Target -eq 'xp' -and $maj -gt 5) { throw "exe не підходить для XP: підсистема $maj.$min (очікувалось 5.x)" }

# Лише потрібні локалі
$loc = Join-Path $rel 'locales'
if (Test-Path $loc) {
  Get-ChildItem $loc -File | Where-Object { $_.BaseName -notin @('en-US', 'uk', 'ru') } | Remove-Item -Force
}
Copy-Item (Join-Path $legacy 'scripts/Install-Roots.cmd') $rel -Force
Copy-Item (Join-Path $legacy 'README-LEGACY.txt') $rel -Force
Copy-Item (Join-Path $repo 'LICENSE.txt') $rel -Force -ErrorAction SilentlyContinue
Copy-Item (Join-Path $CefRoot 'LICENSE.txt') (Join-Path $rel 'CEF-LICENSE.txt') -Force -ErrorAction SilentlyContinue

$zip = Join-Path $OutDir "DMU-Legacy-$version-$Target-$Arch.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path (Join-Path $rel '*') -DestinationPath $zip
$sum = (Get-FileHash $zip -Algorithm SHA256).Hash
"$sum  $(Split-Path -Leaf $zip)" | Out-File -Append -Encoding ascii (Join-Path $OutDir 'SHA256SUMS.txt')
Write-Host "Готово: $zip"

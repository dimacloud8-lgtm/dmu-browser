<#
.SYNOPSIS
  Збірка DMU Browser для Windows: компіляція, тести, розгортання Qt, portable ZIP та (за наявності Inno Setup) інсталятор.

.EXAMPLE
  .\scripts\Build-Windows.ps1 -QtCMakePrefix "C:\Qt\6.8.3\msvc2022_64" -CreateInstaller

  У хмарі (GitHub Actions) запускається автоматично: див. .github/workflows/build.yml
#>
[CmdletBinding()]
param(
    # Каталог Qt (той, що містить bin\windeployqt.exe). За замовчуванням береться з QT_ROOT_DIR / QTDIR.
    [string]$QtCMakePrefix = $(if ($env:QT_ROOT_DIR) { $env:QT_ROOT_DIR } else { $env:QTDIR }),
    [string]$BuildDirectory = "build",
    [string]$StageDirectory = "dist",
    # Версія Tor Browser Expert Bundle для вбудованого Tor (порожньо = без Tor).
    [string]$TorBundleVersion = "",
    [switch]$SkipTests,
    [switch]$CreateInstaller
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

function Step([string]$text) { Write-Host "`n=== $text" -ForegroundColor Cyan }
function Fail([string]$text) { throw $text }
function Run([scriptblock]$command, [string]$message) {
    & $command
    if ($LASTEXITCODE -ne 0) { Fail $message }
}

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

if (-not $QtCMakePrefix -or -not (Test-Path -LiteralPath (Join-Path $QtCMakePrefix "bin\windeployqt.exe"))) {
    Fail "Не знайдено Qt (bin\windeployqt.exe). Передайте -QtCMakePrefix, напр. C:\Qt\6.8.3\msvc2022_64"
}
$QtCMakePrefix = (Resolve-Path $QtCMakePrefix).Path
$version = (Get-Content -LiteralPath (Join-Path $root "VERSION") -Raw).Trim()
$env:PATH = "$QtCMakePrefix\bin;$env:PATH"

Step "Конфігурація CMake (DMU $version)"
Run { cmake -S . -B $BuildDirectory "-DCMAKE_PREFIX_PATH=$QtCMakePrefix" -DCMAKE_BUILD_TYPE=Release } "CMake configure failed."

Step "Компіляція"
Run { cmake --build $BuildDirectory --config Release --parallel } "Build failed."

if (-not $SkipTests) {
    Step "Unit-тести"
    $previousQtPlatform = $env:QT_QPA_PLATFORM
    $hadQtPlatform = Test-Path Env:\QT_QPA_PLATFORM
    try {
        $env:QT_QPA_PLATFORM = "offscreen"
        & ctest --test-dir $BuildDirectory -C Release --output-on-failure --verbose --no-tests=error
        if ($LASTEXITCODE -ne 0) {
            # QTest не завжди потрапляє у вивід CTest на Windows: показуємо його файли звітів.
            $reports = Join-Path $BuildDirectory "test-results"
            if (Test-Path -LiteralPath $reports) {
                Get-ChildItem -LiteralPath $reports -Filter "*.txt" | ForEach-Object {
                    Write-Host "`n----- $($_.Name) -----" -ForegroundColor Yellow
                    Get-Content -LiteralPath $_.FullName
                }
            }
            Fail "Unit-тести не пройшли. Деталі: файли у $reports та вивід вище."
        }
    }
    finally {
        if ($hadQtPlatform) { $env:QT_QPA_PLATFORM = $previousQtPlatform }
        else { Remove-Item Env:\QT_QPA_PLATFORM -ErrorAction SilentlyContinue }
    }
}

$exe = Get-ChildItem -Path $BuildDirectory -Recurse -Filter "DMU.exe" |
    Where-Object { $_.FullName -notmatch "CMakeFiles" } | Select-Object -First 1
if (-not $exe) { Fail "DMU.exe не знайдено у $BuildDirectory" }

Step "Підготовка пакета $StageDirectory\DMU"
$stage = Join-Path (Join-Path $root $StageDirectory) "DMU"
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null
Copy-Item -LiteralPath $exe.FullName -Destination $stage

# Локальні (app-local) бібліотеки CRT: працює на чистій Windows без vc_redist.
$crtDir = $null
if ($env:VCToolsRedistDir) {
    $crtDir = Get-ChildItem -Path (Join-Path $env:VCToolsRedistDir "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue |
        Select-Object -First 1
}

# Опції --webengine у Qt 6 немає: windeployqt сам визначає WebEngine за залежностями exe.
$deployArgs = @("--release")
if ($crtDir) {
    $deployArgs += "--no-compiler-runtime"   # інакше windeployqt додає зайвий vc_redist.x64.exe
} else {
    Write-Warning "Каталог VC CRT не знайдено (VCToolsRedistDir): додається vc_redist.x64.exe від windeployqt."
    $deployArgs += "--compiler-runtime"
}
Run { & (Join-Path $QtCMakePrefix "bin\windeployqt.exe") @deployArgs (Join-Path $stage "DMU.exe") } "windeployqt failed."
if ($crtDir) {
    Copy-Item -Path (Join-Path $crtDir.FullName "*.dll") -Destination $stage -Force
}
# Налагоджувальні QML-плагіни користувачам не потрібні.
Remove-Item -LiteralPath (Join-Path $stage "qmltooling") -Recurse -Force -ErrorAction SilentlyContinue

# Переклад сторінок іде через QtNetwork (HTTPS): потрібен плагін tls.
if (-not (Test-Path -LiteralPath (Join-Path $stage "tls"))) {
    $qtTls = Join-Path $QtCMakePrefix "plugins\tls"
    if (Test-Path -LiteralPath $qtTls) {
        Copy-Item -LiteralPath $qtTls -Destination (Join-Path $stage "tls") -Recurse
        Write-Host "Плагін tls додано з Qt."
    } else {
        Write-Warning "Плагін tls не знайдено: переклад сторінок (HTTPS у QtNetwork) може не працювати."
    }
}

foreach ($required in @("QtWebEngineProcess.exe", "Qt6WebEngineCore.dll", "Qt6Widgets.dll")) {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $required))) {
        Fail "У пакеті відсутній ${required}: розгортання Qt неповне."
    }
}

if (-not (Test-Path -LiteralPath (Join-Path $stage "translations\qtwebengine_locales"))) {
    Write-Warning "Немає translations\qtwebengine_locales: інтерфейс рушія може бути неповним."
}

New-Item -ItemType Directory -Path (Join-Path $stage "docs") -Force | Out-Null
Copy-Item "docs\policy.example.json" (Join-Path $stage "docs")
Copy-Item "README.md", "LICENSE.txt", "CHANGELOG.md", "THIRD-PARTY-NOTICES.txt" $stage

if ($TorBundleVersion) {
    Step "Вбудований Tor ($TorBundleVersion)"
    try {
        & (Join-Path $PSScriptRoot "Fetch-TorBundle.ps1") -Version $TorBundleVersion -Destination (Join-Path $stage "tor")
    } catch {
        Write-Warning "Tor не додано: $($_.Exception.Message)"
    }
}

# Запускачі без інсталяції (працюють і з інсталятором, і з portable-архівом).
$launchers = [ordered]@{
    "Start-DMU.cmd"         = ""
    "Start-DMU-Private.cmd" = " --private"
    "Start-DMU-Tor.cmd"     = " --tor"
}
foreach ($name in $launchers.Keys) {
    $line = '@echo off' + "`r`n" + 'start "" "%~dp0DMU.exe"' + $launchers[$name] + ' %*' + "`r`n"
    [IO.File]::WriteAllText((Join-Path $stage $name), $line, [Text.Encoding]::ASCII)
}

Step "Portable ZIP"
$zip = Join-Path (Join-Path $root $StageDirectory) "DMU-Browser-$version-portable-x64.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
# portable.flag: дані зберігаються в папці data поруч із DMU.exe, а не в профілі Windows.
$flag = Join-Path $stage "portable.flag"
Set-Content -LiteralPath $flag -Value "DMU portable mode" -Encoding ASCII
Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
Remove-Item -LiteralPath $flag -Force
Write-Host "Створено: $zip"

if ($CreateInstaller) {
    Step "Інсталятор Inno Setup"
    $iscc = (Get-Command iscc.exe -ErrorAction SilentlyContinue).Source
    if (-not $iscc) {
        $candidate = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe") |
            Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
        $iscc = $candidate
    }
    if (-not $iscc) { Fail "Inno Setup 6 (ISCC.exe) не знайдено." }
    Run { & $iscc "/DAppVersion=$version" "/DSourceDir=$stage" "/O$(Join-Path $root $StageDirectory)" (Join-Path $root "installer\DMU.iss") } "Inno Setup failed."
}

Step "Готово"
Get-ChildItem (Join-Path $root $StageDirectory) -File | ForEach-Object { Write-Host (" {0}  ({1:N1} МБ)" -f $_.Name, ($_.Length / 1MB)) }

param(
    [Parameter(Mandatory = $true)]
    [string]$TorExe,
    [Parameter(Mandatory = $true)]
    [string]$DmuExe,
    [int]$SocksPort = 9050,
    [int]$BootstrapTimeoutSeconds = 180
)

$ErrorActionPreference = "Stop"

$TorExe = (Resolve-Path $TorExe).Path
$DmuExe = (Resolve-Path $DmuExe).Path
$WorkDir = Join-Path $env:LOCALAPPDATA "DMU\Tor"
$DataDir = Join-Path $WorkDir "data"
$LogFile = Join-Path $WorkDir "tor-bootstrap.log"
$Torrc = Join-Path $WorkDir "torrc"

New-Item -ItemType Directory -Force -Path $DataDir | Out-Null
@"
SocksPort 127.0.0.1:$SocksPort
SafeSocks 1
ClientOnly 1
DataDirectory "$($DataDir -replace '\\','/')"
Log notice file "$($LogFile -replace '\\','/')"
"@ | Set-Content -Encoding ascii $Torrc

Remove-Item $LogFile -Force -ErrorAction SilentlyContinue
$Tor = Start-Process -FilePath $TorExe -ArgumentList @("-f", "`"$Torrc`"") `
    -PassThru -WindowStyle Hidden

try {
    $Deadline = (Get-Date).AddSeconds($BootstrapTimeoutSeconds)
    $Bootstrapped = $false

    while ((Get-Date) -lt $Deadline) {
        if ($Tor.HasExited) {
            throw "Tor завершився з кодом $($Tor.ExitCode). Перевірте $LogFile"
        }

        if (Test-Path $LogFile) {
            $Log = Get-Content $LogFile -Raw -ErrorAction SilentlyContinue
            if ($Log -match "Bootstrapped 100%") {
                $Bootstrapped = $true
                break
            }
        }
        Start-Sleep -Seconds 2
    }

    if (-not $Bootstrapped) {
        throw "Tor не завершив bootstrap за $BootstrapTimeoutSeconds секунд."
    }

    Write-Host "Tor bootstrap завершено. Запускається DMU у Tor proxy mode."
    $Browser = Start-Process -FilePath $DmuExe `
        -ArgumentList @("--tor", "--tor-socks=127.0.0.1:$SocksPort") `
        -PassThru -Wait
}
finally {
    if ($Tor -and -not $Tor.HasExited) {
        Stop-Process -Id $Tor.Id -Force
    }
}

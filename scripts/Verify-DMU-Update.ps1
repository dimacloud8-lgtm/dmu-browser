[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^https://')]
    [string]$ManifestUrl,

    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[A-Fa-f0-9]{40}$')]
    [string]$PublisherThumbprint,

    [string]$OutputDirectory = (Join-Path $env:LOCALAPPDATA 'DMU\Updates')
)

$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$manifestPath = Join-Path $OutputDirectory 'manifest.json'
Invoke-WebRequest -Uri $ManifestUrl -OutFile $manifestPath -UseBasicParsing

$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if (-not $manifest.version -or -not $manifest.url -or -not $manifest.sha256) {
    throw 'Manifest must contain version, url and sha256.'
}
if ($manifest.url -notmatch '^https://') {
    throw 'Update URL must use HTTPS.'
}
if ($manifest.sha256 -notmatch '^[A-Fa-f0-9]{64}$') {
    throw 'Invalid SHA-256 value in manifest.'
}

$fileName = [IO.Path]::GetFileName(([Uri]$manifest.url).AbsolutePath)
if ([string]::IsNullOrWhiteSpace($fileName)) {
    throw 'Update URL does not contain a file name.'
}
$packagePath = Join-Path $OutputDirectory $fileName
Invoke-WebRequest -Uri $manifest.url -OutFile $packagePath -UseBasicParsing

$actualHash = (Get-FileHash -LiteralPath $packagePath -Algorithm SHA256).Hash
if ($actualHash -ne $manifest.sha256.ToUpperInvariant()) {
    Remove-Item -LiteralPath $packagePath -Force
    throw 'Update SHA-256 mismatch. Package rejected.'
}

$signature = Get-AuthenticodeSignature -LiteralPath $packagePath
if ($signature.Status -ne 'Valid' -or -not $signature.SignerCertificate) {
    Remove-Item -LiteralPath $packagePath -Force
    throw 'Package Authenticode signature is not valid. Package rejected.'
}

$actualThumbprint = $signature.SignerCertificate.Thumbprint.Replace(' ', '')
if ($actualThumbprint -ne $PublisherThumbprint.ToUpperInvariant()) {
    Remove-Item -LiteralPath $packagePath -Force
    throw 'Publisher certificate does not match the pinned thumbprint.'
}

Write-Host "Verified update package: $packagePath"
Write-Host "Version: $($manifest.version)"
Write-Host 'Package is verified but has NOT been installed or executed.'

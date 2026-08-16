[CmdletBinding()]
param(
  [ValidateSet('Auto','Universal','RTX')]
  [string]$Mode = 'Auto',
  [string]$SdkDir,
  [string]$HereSpherePath,
  [switch]$NoShortcut
)

$ErrorActionPreference = 'Stop'
$scriptPath = $MyInvocation.MyCommand.Path
if ([string]::IsNullOrWhiteSpace($scriptPath)) { throw 'Unable to determine build/install script path.' }
$repo = (Resolve-Path (Join-Path (Split-Path -Parent $scriptPath) '..')).Path
if ([string]::IsNullOrWhiteSpace($SdkDir)) { $SdkDir = Join-Path $repo 'third_party\RTXVideoSDK' }
$SdkDir = [System.IO.Path]::GetFullPath($SdkDir)

Write-Host ''
Write-Host 'HereClarity — build + install' -ForegroundColor Cyan
Write-Host ('=' * 72)
Write-Host 'GitHub distribution is source-only: this compiles locally, then installs the local build.'
Write-Host "Repo root   : $repo"
Write-Host "SDK root    : $SdkDir"
Write-Host ''

& (Join-Path $repo 'tools\Build-HereClarity.ps1') -Mode $Mode -SdkDir $SdkDir
if ($LASTEXITCODE) { throw 'Build step failed.' }

$metadataPath = Join-Path $repo 'build\hereclarity-last-build.json'
if (-not (Test-Path $metadataPath)) { throw "Build metadata was not created at $metadataPath" }
$metadata = Get-Content $metadataPath -Raw | ConvertFrom-Json
$buildBin = [string]$metadata.buildBin
if (-not (Test-Path (Join-Path $buildBin 'xinput1_3.dll'))) { throw "Built proxy not found at $buildBin" }

Write-Host ''
Write-Host "Installing local $($metadata.mode) build..." -ForegroundColor Cyan
$params = @{ BuildDir = $buildBin }
if ($HereSpherePath) { $params['HereSpherePath'] = $HereSpherePath }
if ($NoShortcut) { $params['NoShortcut'] = $true }
& (Join-Path $repo 'installer\Install-HereClarity.ps1') @params

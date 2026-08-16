[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)]
  [string]$BuildDir,
  [string]$HereSpherePath,
  [switch]$NoShortcut
)
$ErrorActionPreference = 'Stop'

function Find-HereSphere {
  param([string]$Hint)
  $candidates = New-Object System.Collections.Generic.List[string]
  if ($Hint) { $candidates.Add($Hint) }
  foreach ($root in @(
    (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath,
    "$env:ProgramFiles\Steam",
    "${env:ProgramFiles(x86)}\Steam"
  )) {
    if ($root) { $candidates.Add((Join-Path $root 'steamapps\common\HereSphere')) }
  }
  $steam = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
  if ($steam) {
    $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
    if (Test-Path $vdf) {
      foreach ($line in Get-Content $vdf) {
        if ($line -match '"path"\s+"([^"]+)"') {
          $lib = $Matches[1] -replace '\\\\','\'
          $candidates.Add((Join-Path $lib 'steamapps\common\HereSphere'))
        }
      }
    }
  }
  foreach ($c in ($candidates | Select-Object -Unique)) {
    $roots = @($c, (Split-Path $c -Parent))
    foreach ($r in $roots) {
      if (-not $r) { continue }
      $exe = Join-Path $r 'HereSphere\Binaries\Win64\HereSphere-Win64-Shipping.exe'
      if (Test-Path $exe) { return (Resolve-Path $r).Path }
      if ((Split-Path $r -Leaf) -eq 'Win64' -and (Test-Path (Join-Path $r 'HereSphere-Win64-Shipping.exe'))) {
        return (Resolve-Path (Join-Path $r '..\..\..')).Path
      }
    }
  }
  return $null
}

if (Get-Process 'HereSphere-Win64-Shipping' -ErrorAction SilentlyContinue) {
  throw 'Please close HereSphere before installing HereClarity.'
}

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$BuildDir = [System.IO.Path]::GetFullPath($BuildDir)
foreach ($required in @('xinput1_3.dll','HereClarityConfig.exe')) {
  if (-not (Test-Path (Join-Path $BuildDir $required))) {
    throw "Local build output is missing $required at $BuildDir. Run install.bat from the repository root."
  }
}
$shaderSource = Join-Path $BuildDir 'HereClarity.shaders'
if (-not (Test-Path $shaderSource)) { throw "Local build output is missing shaders at $shaderSource" }

$gameRoot = Find-HereSphere $HereSpherePath
if (-not $gameRoot) { throw 'HereSphere Steam installation not found. Re-run with -HereSpherePath "D:\SteamLibrary\steamapps\common\HereSphere".' }
$target = Join-Path $gameRoot 'HereSphere\Binaries\Win64'
$exe = Join-Path $target 'HereSphere-Win64-Shipping.exe'
$hash = (Get-FileHash $exe -Algorithm SHA256).Hash.ToLowerInvariant()
$size = (Get-Item $exe).Length

Write-Host ''
Write-Host 'HereClarity installer' -ForegroundColor Cyan
Write-Host "HereSphere : $gameRoot"
Write-Host "Build SHA  : $hash"
Write-Host "Build size : $size"
Write-Host "Local build: $BuildDir"

$known = Get-ChildItem (Join-Path $repo 'signatures') -Filter '*.sig' -ErrorAction SilentlyContinue |
  Where-Object { (Get-Content $_.FullName -Raw).ToLowerInvariant().Contains($hash) }
if (-not $known) {
  Write-Warning 'This HereSphere build has no matching media-render signature. Installation is allowed, but HereClarity will fail safe and leave media enhancement disabled until a compatible signature is added.'
}

$backup = Join-Path $target 'HereClarity.backup'
$newBackup = Join-Path $backup 'xinput1_3.dll'

$existingProxy = Join-Path $target 'xinput1_3.dll'
if (Test-Path $existingProxy) {
  $existingProduct = (Get-Item $existingProxy).VersionInfo.ProductName
  $ours = $existingProduct -eq 'HereClarity'
  if (-not $ours) {
    $ourBuildHash = (Get-FileHash (Join-Path $BuildDir 'xinput1_3.dll') -Algorithm SHA256).Hash
    $existingHash = (Get-FileHash $existingProxy -Algorithm SHA256).Hash
    if ($existingHash -ne $ourBuildHash -and -not (Test-Path $newBackup)) {
      New-Item -ItemType Directory -Force -Path $backup | Out-Null
      Copy-Item $existingProxy $newBackup
      Write-Host 'Backed up an existing xinput1_3.dll from another tool.' -ForegroundColor Yellow
    }
  }
}

Copy-Item (Join-Path $BuildDir 'xinput1_3.dll') $target -Force
Copy-Item (Join-Path $BuildDir 'HereClarityConfig.exe') $target -Force

$newConfig = Join-Path $target 'HereClarity.ini'
if (-not (Test-Path $newConfig)) {
  Copy-Item (Join-Path $repo 'config\HereClarity.ini') $newConfig
}

$signatureTarget = Join-Path $target 'HereClarity.signatures'
New-Item -ItemType Directory -Force -Path $signatureTarget | Out-Null
Copy-Item (Join-Path $repo 'signatures\*.sig') $signatureTarget -Force

$shaderTarget = Join-Path $target 'HereClarity.shaders'
if (Test-Path $shaderTarget) { Remove-Item $shaderTarget -Recurse -Force }
Copy-Item $shaderSource $shaderTarget -Recurse -Force

# RTX feature DLLs are copied only from this user's local RTX build output.
# Universal builds deliberately remove any previous HereClarity copies.
$rtxDlls = @('nvngx_vsr.dll','nvngx_truehdr.dll')
foreach ($dll in $rtxDlls) {
  $from = Join-Path $BuildDir $dll
  $to = Join-Path $target $dll
  if (Test-Path $from) { Copy-Item $from $to -Force }
  else { Remove-Item $to -Force -ErrorAction SilentlyContinue }
}

Copy-Item (Join-Path $PSScriptRoot 'Uninstall-HereClarity.ps1') (Join-Path $target 'Uninstall-HereClarity.ps1') -Force
Copy-Item (Join-Path $PSScriptRoot 'uninstall.bat') (Join-Path $target 'uninstall-hereclarity.bat') -Force
Remove-Item (Join-Path $target 'HereClarity.disabled') -Force -ErrorAction SilentlyContinue

$version = (Get-Content (Join-Path $repo 'VERSION.txt') -Raw).Trim()
$installManifest = [ordered]@{
  version = $version
  proxySha256 = (Get-FileHash (Join-Path $target 'xinput1_3.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
  installedAtUtc = [DateTime]::UtcNow.ToString('o')
  previousProxyBackedUp = Test-Path $newBackup
  localBuild = $true
  rtxRuntimeInstalled = (Test-Path (Join-Path $target 'nvngx_vsr.dll')) -and (Test-Path (Join-Path $target 'nvngx_truehdr.dll'))
}
$manifestPath = Join-Path $target 'HereClarity.install.json'
$installManifest | ConvertTo-Json | Set-Content -Path $manifestPath -Encoding utf8

if (-not $NoShortcut) {
  $start = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\HereClarity Config.lnk'
  $ws = New-Object -ComObject WScript.Shell
  $sc = $ws.CreateShortcut($start)
  $sc.TargetPath = Join-Path $target 'HereClarityConfig.exe'
  $sc.WorkingDirectory = $target
  $sc.Save()
}

Write-Host ''
Write-Host 'Installed.' -ForegroundColor Green
Write-Host 'Launch HereSphere normally from Steam.'
Write-Host "Settings: $(Join-Path $target 'HereClarityConfig.exe')"
Write-Host 'Hotkeys : Ctrl+Shift+E = A/B bypass, V = backend cycle, P = proof, T = red test, C = focus/open controls, H = experimental HDR'
if (-not $known) { Write-Host 'NOTE: this HereSphere build is unsupported; the config Status panel will clearly show enhancement as blocked.' -ForegroundColor Yellow }

[CmdletBinding()]
param([string]$HereSpherePath,[switch]$PurgeConfig)
$ErrorActionPreference='Stop'
if (Get-Process 'HereSphere-Win64-Shipping' -ErrorAction SilentlyContinue) { throw 'Please close HereSphere before uninstalling HereClarity.' }
function Resolve-Target([string]$hint) {
  if ($hint) {
    if (Test-Path (Join-Path $hint 'HereSphere-Win64-Shipping.exe')) { return (Resolve-Path $hint).Path }
    $p=Join-Path $hint 'HereSphere\Binaries\Win64'; if(Test-Path (Join-Path $p 'HereSphere-Win64-Shipping.exe')){return (Resolve-Path $p).Path}
  }
  if(Test-Path (Join-Path $PSScriptRoot 'HereSphere-Win64-Shipping.exe')){return $PSScriptRoot}
  $steam=(Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
  if($steam){$p=Join-Path $steam 'steamapps\common\HereSphere\HereSphere\Binaries\Win64';if(Test-Path (Join-Path $p 'HereSphere-Win64-Shipping.exe')){return $p}}
  return $null
}
$t=Resolve-Target $HereSpherePath;if(-not $t){throw 'HereSphere installation not found.'}
New-Item -ItemType File -Force -Path (Join-Path $t 'HereClarity.disabled') | Out-Null
$cfg=Join-Path $t 'HereClarity.ini'
if((Test-Path $cfg)-and(-not $PurgeConfig)){$save=Join-Path $env:LOCALAPPDATA 'HereClarity';New-Item -ItemType Directory -Force -Path $save|Out-Null;Copy-Item $cfg (Join-Path $save 'HereClarity.ini') -Force}
$proxy = Join-Path $t 'xinput1_3.dll'
$manifestPath = Join-Path $t 'HereClarity.install.json'
$removeProxy = $false
if (Test-Path $proxy) {
  if (Test-Path $manifestPath) {
    try {
      $manifest = Get-Content $manifestPath -Raw | ConvertFrom-Json
      $currentHash = (Get-FileHash $proxy -Algorithm SHA256).Hash.ToLowerInvariant()
      $removeProxy = $currentHash -eq ([string]$manifest.proxySha256).ToLowerInvariant()
    } catch {
      Write-Warning "Could not read HereClarity.install.json: $($_.Exception.Message)"
    }
  }
  if (-not $removeProxy) {
    $product = (Get-Item $proxy).VersionInfo.ProductName
    $removeProxy = $product -eq 'HereClarity'
  }
}
if ($removeProxy) {
  Remove-Item $proxy -Force -ErrorAction SilentlyContinue
  $old = Join-Path $t 'HereClarity.backup\xinput1_3.dll'
  if (Test-Path $old) { Move-Item $old $proxy -Force }
  Remove-Item $manifestPath -Force -ErrorAction SilentlyContinue
} elseif (Test-Path $proxy) {
  Write-Warning 'xinput1_3.dll no longer matches the installed HereClarity proxy. It was left untouched, and the previous proxy backup/install manifest were preserved.'
} else {
  Remove-Item $manifestPath -Force -ErrorAction SilentlyContinue
}
foreach($name in @(
  'HereClarityConfig.exe','HereClarity.status.json','HereClarity.log','nvngx_vsr.dll','nvngx_truehdr.dll','HereClarity.ini'
)){Remove-Item (Join-Path $t $name) -Force -ErrorAction SilentlyContinue}
foreach($folder in @('HereClarity.signatures','HereClarity.shaders')) {
  Remove-Item (Join-Path $t $folder) -Recurse -Force -ErrorAction SilentlyContinue
}
Remove-Item (Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\HereClarity Config.lnk') -Force -ErrorAction SilentlyContinue
Remove-Item (Join-Path $t 'HereClarity.disabled') -Force -ErrorAction SilentlyContinue
if ($removeProxy -or -not (Test-Path $proxy)) {
  Remove-Item (Join-Path $t 'HereClarity.backup') -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host 'HereClarity removed. The HereSphere executable and PAK were never modified.' -ForegroundColor Green
if(-not $PurgeConfig){Write-Host "Config backup: $env:LOCALAPPDATA\HereClarity\HereClarity.ini"}

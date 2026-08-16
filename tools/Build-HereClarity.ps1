[CmdletBinding()]
param(
  [ValidateSet('Auto','Universal','RTX')]
  [string]$Mode = 'Auto',
  [string]$SdkDir
)

$ErrorActionPreference = 'Stop'
$scriptPath = $MyInvocation.MyCommand.Path
if ([string]::IsNullOrWhiteSpace($scriptPath)) { throw 'Unable to determine build-script path.' }
$scriptDir = Split-Path -Parent $scriptPath
$repo = (Resolve-Path (Join-Path $scriptDir '..')).Path
if ($env:HCLR_REPO_ROOT) {
  $launcherRepo = [System.IO.Path]::GetFullPath($env:HCLR_REPO_ROOT)
  if ([System.IO.Path]::GetFullPath($repo) -ne $launcherRepo.TrimEnd('\')) {
    Write-Warning "Launcher repo root differs from script repo root: launcher=$launcherRepo script=$repo"
  }
}
if ([string]::IsNullOrWhiteSpace($SdkDir)) {
  $SdkDir = Join-Path $repo 'third_party\RTXVideoSDK'
}
$SdkDir = [System.IO.Path]::GetFullPath($SdkDir)
$version = (Get-Content (Join-Path $repo 'VERSION.txt') -Raw).Trim()

function Require-Command([string]$Name, [string]$InstallHint) {
  $cmd = Get-Command $Name -ErrorAction SilentlyContinue
  if (-not $cmd) { throw "$Name was not found. $InstallHint" }
  return $cmd.Source
}

function Find-SdkFile([string]$Root, [string]$PreferredRelativePath, [string]$Name) {
  $preferred = Join-Path $Root $PreferredRelativePath
  if (Test-Path $preferred) { return [System.IO.Path]::GetFullPath($preferred) }
  if (-not (Test-Path $Root)) { return $null }
  return Get-ChildItem $Root -Recurse -File -Filter $Name -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -notmatch '\\arm64\\' } |
    Select-Object -ExpandProperty FullName -First 1
}

function Get-RtxSdkLayout([string]$Root) {
  $rootPath = [System.IO.Path]::GetFullPath($Root)
  $include = Join-Path $rootPath 'include'
  $requiredHeaders = @(
    'nvsdk_ngx.h',
    'nvsdk_ngx_defs_vsr.h',
    'nvsdk_ngx_helpers_vsr.h',
    'nvsdk_ngx_defs_truehdr.h',
    'nvsdk_ngx_helpers_truehdr.h'
  )
  $missingHeaders = @($requiredHeaders | Where-Object { -not (Test-Path (Join-Path $include $_)) })

  $candidateLibs = @('nvsdk_ngx_s.lib','nvsdk_ngx_d.lib','nvsdk_ngx.lib')
  $importLib = $candidateLibs |
    ForEach-Object { Join-Path $rootPath "lib\Windows\x64\$_" } |
    Where-Object { Test-Path $_ } |
    Select-Object -First 1
  if (-not $importLib -and (Test-Path $rootPath)) {
    $importLib = Get-ChildItem $rootPath -Recurse -File -ErrorAction SilentlyContinue |
      Where-Object {
        $_.Name -in $candidateLibs -and
        $_.FullName -notmatch '\\arm64\\' -and
        ($_.FullName -match '\\x64\\' -or $_.FullName -match '\\x86_64\\')
      } |
      Select-Object -ExpandProperty FullName -First 1
  }

  $vsrRuntime = Find-SdkFile $rootPath 'bin\Windows\x64\rel\nvngx_vsr.dll' 'nvngx_vsr.dll'
  $hdrRuntime = Find-SdkFile $rootPath 'bin\Windows\x64\rel\nvngx_truehdr.dll' 'nvngx_truehdr.dll'
  [pscustomobject]@{
    Root = $rootPath
    Include = $include
    ImportLibrary = $importLib
    VsrRuntime = $vsrRuntime
    HdrRuntime = $hdrRuntime
    MissingHeaders = $missingHeaders
    Complete = ((Test-Path $include) -and $missingHeaders.Count -eq 0 -and
                [bool]$importLib -and [bool]$vsrRuntime -and [bool]$hdrRuntime)
  }
}

if ($env:OS -ne 'Windows_NT') {
  throw 'HereClarity builds target 64-bit Windows. Run this script from Windows PowerShell/PowerShell.'
}

$null = Require-Command 'cmake.exe' 'Install CMake 3.25+ and make sure it is on PATH.'
$null = Require-Command 'git.exe' 'Install Git for Windows and make sure it is on PATH. CMake uses Git to fetch pinned FidelityFX/MinHook sources.'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
  throw 'Visual Studio 2022 was not detected. Install Visual Studio 2022 (or Build Tools 2022) with the Desktop development with C++ workload.'
}
$vsInstall = & $vswhere -latest -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsInstall) {
  throw 'Visual Studio 2022 is installed, but the x64 C++ build tools are missing. Add the Desktop development with C++ workload in Visual Studio Installer.'
}

$fxc = Get-Command fxc.exe -ErrorAction SilentlyContinue
if (-not $fxc) {
  $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
  if (Test-Path $kits) {
    $fxc = Get-ChildItem $kits -Recurse -Filter fxc.exe -File -ErrorAction SilentlyContinue |
      Where-Object { $_.FullName -match '\\x64\\fxc\.exe$' } |
      Sort-Object FullName -Descending |
      Select-Object -First 1
  }
}
if (-not $fxc) {
  throw 'Windows SDK fxc.exe was not found. Add a Windows 10/11 SDK in Visual Studio Installer (Individual components or the Desktop C++ workload).'
}

$sdkLayout = Get-RtxSdkLayout $SdkDir
$selected = $Mode
if ($selected -eq 'Auto') { $selected = if ($sdkLayout.Complete) { 'RTX' } else { 'Universal' } }
if ($selected -eq 'RTX' -and -not $sdkLayout.Complete) {
  $headerDetail = if ($sdkLayout.MissingHeaders.Count) { "Missing headers: " + ($sdkLayout.MissingHeaders -join ', ') } else { 'Headers: OK' }
  $libraryDetail = if ($sdkLayout.ImportLibrary) { "x64 NGX library: $($sdkLayout.ImportLibrary)" } else { 'x64 NGX library: NOT FOUND' }
  $vsrDetail = if ($sdkLayout.VsrRuntime) { "VSR runtime: $($sdkLayout.VsrRuntime)" } else { 'VSR runtime: nvngx_vsr.dll NOT FOUND' }
  $hdrDetail = if ($sdkLayout.HdrRuntime) { "HDR runtime: $($sdkLayout.HdrRuntime)" } else { 'HDR runtime: nvngx_truehdr.dll NOT FOUND' }
  throw @"
RTX build requested, but a complete NVIDIA RTX Video SDK was not found at:
  $($sdkLayout.Root)

$headerDetail
$libraryDetail
$vsrDetail
$hdrDetail

By default HereClarity looks under:
  third_party\RTXVideoSDK\

You can keep the SDK anywhere and pass -SdkDir to its root. The SDK itself is
never committed or uploaded by HereClarity.
"@
}

$preset = if ($selected -eq 'RTX') { 'rtx' } else { 'universal' }
$buildRoot = Join-Path $repo "build\$preset"
$buildBin = Join-Path $buildRoot 'bin\Release'

Write-Host ''
Write-Host 'HereClarity build' -ForegroundColor Cyan
Write-Host ('=' * 72)
Write-Host "Repo root   : $repo"
Write-Host "Mode        : $selected"
Write-Host "CMake preset: $preset"
Write-Host "Output      : $buildBin"
if ($selected -eq 'RTX') {
  Write-Host "RTX SDK     : $($sdkLayout.Root)" -ForegroundColor Green
  Write-Host 'RTX features: VSR + HDR runtime found' -ForegroundColor Green
} else {
  Write-Host 'RTX SDK     : not used (Cleanup / FSR 1 / CAS remain enabled)' -ForegroundColor Yellow
  if ($Mode -eq 'Auto' -and (Test-Path $SdkDir)) {
    Write-Host 'Auto note   : SDK folder exists but is incomplete, so Universal was selected.' -ForegroundColor Yellow
  }
}
Write-Host ''

Push-Location $repo
try {
  Write-Host '[1/3] Configuring...' -ForegroundColor Cyan
  if ($selected -eq 'RTX') {
    & cmake --fresh --preset rtx "-DRTX_VIDEO_SDK_DIR=$SdkDir"
  } else {
    & cmake --fresh --preset universal
  }
  if ($LASTEXITCODE) { throw 'CMake configure failed. See the messages above for the missing prerequisite or compiler error.' }

  Write-Host '[2/3] Validating HLSL shaders...' -ForegroundColor Cyan
  & (Join-Path $repo 'tools\validate-shaders.ps1') -BuildDir $buildRoot
  if ($LASTEXITCODE) { throw 'Shader validation failed.' }

  Write-Host '[3/3] Building Release configuration...' -ForegroundColor Cyan
  & cmake --build --preset $preset --parallel
  if ($LASTEXITCODE) { throw 'CMake build failed.' }

  foreach ($required in @('xinput1_3.dll','HereClarityConfig.exe')) {
    if (-not (Test-Path (Join-Path $buildBin $required))) {
      throw "Build completed but expected output is missing: $(Join-Path $buildBin $required)"
    }
  }

  if ($selected -eq 'RTX') {
    Copy-Item $sdkLayout.VsrRuntime (Join-Path $buildBin 'nvngx_vsr.dll') -Force
    Copy-Item $sdkLayout.HdrRuntime (Join-Path $buildBin 'nvngx_truehdr.dll') -Force
  } else {
    Remove-Item (Join-Path $buildBin 'nvngx_vsr.dll') -Force -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $buildBin 'nvngx_truehdr.dll') -Force -ErrorAction SilentlyContinue
  }

  $metadataDir = Join-Path $repo 'build'
  New-Item -ItemType Directory -Force -Path $metadataDir | Out-Null
  [ordered]@{
    version = $version
    mode = $selected
    buildBin = $buildBin
    sdkRoot = if ($selected -eq 'RTX') { $sdkLayout.Root } else { $null }
    rtxRuntimeIncluded = ($selected -eq 'RTX')
  } | ConvertTo-Json | Set-Content (Join-Path $metadataDir 'hereclarity-last-build.json') -Encoding utf8

  Write-Host ''
  Write-Host 'Build succeeded.' -ForegroundColor Green
  Write-Host "Binaries: $buildBin"
  if ($selected -eq 'RTX') { Write-Host 'RTX VSR/HDR runtime DLLs were copied from your local SDK into this local build output.' -ForegroundColor Green }
} finally {
  Pop-Location
}

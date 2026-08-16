[CmdletBinding()]
param(
  [string]$SourceDir,
  [string]$BuildDir
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($SourceDir)) { $SourceDir = $repo }
if ([string]::IsNullOrWhiteSpace($BuildDir)) { $BuildDir = Join-Path $repo 'build\universal' }
$SourceDir = [System.IO.Path]::GetFullPath($SourceDir)
$BuildDir = [System.IO.Path]::GetFullPath($BuildDir)

function Find-Fxc {
  $command = Get-Command fxc.exe -ErrorAction SilentlyContinue
  if ($command) { return $command.Source }

  $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
  if (Test-Path $kits) {
    $match = Get-ChildItem $kits -Recurse -Filter fxc.exe -File -ErrorAction SilentlyContinue |
      Where-Object { $_.FullName -match '\\x64\\fxc\.exe$' } |
      Sort-Object FullName -Descending |
      Select-Object -First 1
    if ($match) { return $match.FullName }
  }
  throw 'fxc.exe was not found. Install the Windows SDK / Visual Studio Desktop C++ workload.'
}

$fsr = Join-Path $BuildDir '_deps\fidelityfx_fsr-src\ffx-fsr'
$cas = Join-Path $BuildDir '_deps\fidelityfx_cas-src\ffx-cas'
if (-not (Test-Path (Join-Path $fsr 'ffx_fsr1.h'))) {
  throw "FSR headers were not fetched at $fsr. Run CMake configure first."
}
if (-not (Test-Path (Join-Path $cas 'ffx_cas.h'))) {
  throw "CAS headers were not fetched at $cas. Run CMake configure first."
}

$fxc = Find-Fxc
$out = Join-Path $BuildDir 'shader-validation'
New-Item -ItemType Directory -Force -Path $out | Out-Null

# Cleanup is compiled as 15 feature permutations at runtime. Validate every
# non-empty mask here too so a rarely-used slider combination cannot be the
# first place a macro-specific HLSL error is discovered.
$cleanupSource = Join-Path $SourceDir 'shaders\Cleanup.hlsl'
for ($mask = 1; $mask -lt 16; $mask++) {
  $defines = @(
    '/D', "HCLR_ENABLE_DENOISE=$([int](($mask -band 1) -ne 0))",
    '/D', "HCLR_ENABLE_DEBAND=$([int](($mask -band 2) -ne 0))",
    '/D', "HCLR_ENABLE_DEBLOCK=$([int](($mask -band 4) -ne 0))",
    '/D', "HCLR_ENABLE_DERING=$([int](($mask -band 8) -ne 0))",
    '/D', 'HCLR_EXTREME_CAPABLE=0'
  )
  $target = Join-Path $out ("Cleanup-mask-{0:X}.cso" -f $mask)
  Write-Host ("Validating Cleanup.hlsl permutation 0x{0:X}" -f $mask) -ForegroundColor Cyan
  & $fxc /nologo /Ges /T cs_5_0 /E mainCS @defines /I $fsr /I $cas /Fo $target $cleanupSource
  if ($LASTEXITCODE) { throw ("Shader compilation failed: Cleanup.hlsl permutation 0x{0:X}" -f $mask) }
}

# The all-100% Obvious Effect Test intentionally uses a wider tile. Keep it as
# a separate permutation so normal all-feature presets do not pay that cost.
$extremeTarget = Join-Path $out 'Cleanup-extreme.cso'
Write-Host 'Validating Cleanup.hlsl extreme diagnostic permutation' -ForegroundColor Cyan
& $fxc /nologo /Ges /T cs_5_0 /E mainCS `
  /D HCLR_ENABLE_DENOISE=1 /D HCLR_ENABLE_DEBAND=1 `
  /D HCLR_ENABLE_DEBLOCK=1 /D HCLR_ENABLE_DERING=1 `
  /D HCLR_EXTREME_CAPABLE=1 `
  /I $fsr /I $cas /Fo $extremeTarget $cleanupSource
if ($LASTEXITCODE) { throw 'Shader compilation failed: Cleanup.hlsl extreme diagnostic permutation' }

$shaders = @('FsrEasu.hlsl', 'FsrRcas.hlsl', 'Cas.hlsl', 'DebugTint.hlsl', 'Proof.hlsl')
foreach ($shader in $shaders) {
  $source = Join-Path $SourceDir "shaders\$shader"
  $target = Join-Path $out ([IO.Path]::ChangeExtension($shader, '.cso'))
  Write-Host "Validating $shader" -ForegroundColor Cyan
  & $fxc /nologo /Ges /T cs_5_0 /E mainCS /I $fsr /I $cas /Fo $target $source
  if ($LASTEXITCODE) { throw "Shader compilation failed: $shader" }
}
Write-Host 'All universal enhancement shaders and cleanup permutations compiled successfully.' -ForegroundColor Green

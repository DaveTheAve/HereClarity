# Configuration

HereClarity is configured through **HereClarity Config** (`Ctrl+Shift+C`) or the live `HereClarity.ini` beside HereSphere. Changes made in the control panel apply automatically; there is no separate Save button.

## Hotkeys

| Hotkey | Action |
|---|---|
| `Ctrl+Shift+C` | Open/focus HereClarity Config |
| `Ctrl+Shift+E` | A/B bypass: enhancement off / restore previous mode |
| `Ctrl+Shift+V` | Cycle `Auto -> RTX -> FSR1 -> CAS -> Off` |
| `Ctrl+Shift+H` | Toggle experimental RTX Video HDR |
| `Ctrl+Shift+P` | Cycle `Off -> Split -> Difference -> Flicker -> Off` |
| `Ctrl+Shift+T` | Toggle the video-only Red Path Test |

## Detail modes

Only one detail-recovery backend runs per frame.

| Mode | Behavior |
|---|---|
| `Auto` | RTX VSR when available; otherwise FSR 1 for genuinely lower-resolution sources or CAS for already-large sources |
| `RTX` | Request RTX VSR, with universal fallback when enabled and RTX evaluation is unavailable |
| `FSR1` | FidelityFX FSR 1 EASU spatial upscale followed by RCAS |
| `CAS` | Native-resolution FidelityFX CAS sharpening |
| `Off` | No detail-recovery backend; cleanup and experimental HDR remain independently controlled |

Compression cleanup runs before the universal FSR/CAS path. By default it is skipped before RTX VSR so NVIDIA's model receives the original frame; advanced users can test `CleanupBeforeRTX=1`.

## Source-quality presets

HereClarity treats **resolution and source quality as separate problems**. A high-resolution file can still be bitrate-starved, blocky, banded, ringy, or soft.

- **Balanced** — conservative general-purpose default.
- **Compression Rescue** — high-resolution material hurt mainly by compression; native-resolution cleanup + mild CAS.
- **Blocky / Low Bitrate** — stronger deblocking with conservative sharpening.
- **Soft / Blurry** — light cleanup with stronger native-resolution CAS.
- **Cleanup Only** — artifact suppression without added sharpening/upscaling.
- **Low-Res Upscale** — modest spatial upscale for genuinely resolution-limited material.

Manual slider edits automatically switch the preset to `Custom`.

## Recommended defaults

```ini
[Enhancement]
Preset=Balanced
Mode=Auto
Cleanup=1
DenoiseStrength=0.10
DebandStrength=0.08
DeblockStrength=0.10
DeringStrength=0.08
UpscaleScale=1.20
CASStrength=0.28
RCASStrength=0.20
AutoUpscaleMaxInputWidth=4096
AllowHighResAutoUpscale=0
MaxOutputWidth=7680
MaxOutputHeight=4320
MaxProcessingFPS=60

[RTXVideo]
VSR=1
VSRQuality=3
HDR=0
HDRExperimentalAcknowledged=0
AutoBypassProbableHDR=1
```

### Cleanup controls

- `DenoiseStrength` — suppresses noise in locally flat regions. Too much can make skin/fabric look waxy.
- `DebandStrength` — reduces quantized gradients/banding.
- `DeblockStrength` — reduces codec block boundaries while attempting to preserve real edges.
- `DeringStrength` — suppresses ringing/halo artifacts around high-contrast edges.

### Detail controls

- `UpscaleScale` — requested spatial upscale factor for FSR/RTX paths, subject to backend and output limits.
- `CASStrength` — native-resolution CAS strength.
- `RCASStrength` — FSR 1 RCAS sharpening strength.
- `AutoUpscaleMaxInputWidth` — source-width threshold used by Auto when deciding whether FSR upscaling makes sense.
- `AllowHighResAutoUpscale=0` — keeps Auto from manufacturing a larger FSR texture for already-high-resolution sources.
- `MaxOutputWidth` / `MaxOutputHeight` — clamps output size to control VRAM use.
- `MaxProcessingFPS` — prevents repeated presentation binds from re-running enhancement above the configured rate.

For large VR sources, start around `UpscaleScale=1.20`. A larger scale is not automatically better if the source is compression-limited rather than resolution-limited.

## RTX Video VSR and HDR

RTX support is compiled locally only when you provide a complete NVIDIA RTX Video SDK. The SDK is not included in this repository.

The default detected layout is:

```text
third_party\RTXVideoSDK\
├── include\
├── lib\Windows\x64\
└── bin\Windows\x64\rel\
    ├── nvngx_vsr.dll
    └── nvngx_truehdr.dll
```

You may keep the SDK elsewhere:

```powershell
.\install.bat -Mode RTX -SdkDir "D:\SDKs\RTXVideoSDK"
```

`Auto` builds RTX when the required headers, x64 NGX import library, `nvngx_vsr.dll`, and `nvngx_truehdr.dll` are present; otherwise it builds the Universal Cleanup + FSR 1 + CAS path.

RTX Video HDR is **experimental** and defaults off. VSR does not require HDR. When both are enabled, VSR runs before HDR. `AutoBypassProbableHDR=1` avoids SDR-to-HDR conversion for resources whose format strongly suggests an existing HDR/10-bit path.

## Visual proof

Use proof modes when you want to verify what HereClarity is changing:

- **50/50 Split** — untouched source on the left, enhanced output on the right.
- **Difference Heatmap** — visualizes pixel-change magnitude; it is not a quality score.
- **Flicker A/B** — alternates untouched/enhanced output every 500 ms, including while paused.
- **Red Path Test** — turns the confirmed video presentation texture red. This proves HereClarity reaches the movie texture; it does not prove the enhancement itself is good.
- **Obvious Effect Test** — intentionally exaggerated cleanup + split view for a no-ambiguity pipeline check. Do not use it as a viewing preset.

For ordinary quality comparisons, pause on a detailed frame and use Split or Flicker. Compare skin, hair, fabric, gradients, block boundaries, ringing, and high-contrast edges rather than HereSphere's UI, which HereClarity intentionally does not process.

## Safe mode

Create an empty file beside `HereSphere-Win64-Shipping.exe`:

```text
HereClarity.disabled
```

On the next launch, the XInput proxy forwards XInput but installs no graphics/media hooks.

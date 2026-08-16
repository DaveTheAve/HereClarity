# HereClarity

**Real-time video enhancement for HereSphere. Cleaner detail, sharper scaling, smarter image processing, and optional NVIDIA RTX Video all without explaining to your wife why “just one more hard drive” is apparently necessary.**

![HereClarity — real-time video enhancement for HereSphere](docs/assets/hereclarity-hero.svg)

HereClarity is an **unofficial, source-available HereSphere mod** that enhances the decoded video texture before HereSphere applies stereo projection, lens correction, HSP image settings, subtitles, UI, and VR presentation.

> **Project status: v0.5.0-alpha — Developer Preview**
>
> **GitHub distribution is source-only.** This repository does not publish a precompiled `xinput1_3.dll`, config EXE, NVIDIA runtime DLLs, or an installable binary ZIP.
>
> Run `install.bat` from the source checkout. HereClarity compiles on your PC and installs that local build into HereSphere.

## Why HereClarity?

Because the job is bigger than “RTX.” The Universal path is vendor-neutral D3D11 code and provides compression cleanup, FidelityFX FSR 1, and FidelityFX CAS. When you separately obtain the NVIDIA RTX Video SDK, the same installer can compile RTX Video Super Resolution and RTX Video HDR support into your local build.

## What it does

HereClarity targets the **confirmed video presentation texture**, not HereSphere's scene/UI framebuffer.

```text
HereSphere / Windows Media Foundation
                |
        decoded D3D11 media texture
                |
   [cleanup: denoise / deband / deblock / dering]
                |
      exactly one detail backend
       RTX VSR | FSR 1 | CAS
                |
       [optional experimental RTX HDR]
                |
 HereSphere HSP / projection / lens / UI
                |
              SteamVR
```

That gives us a useful rule: **improve the movie, not the menus.**

HereClarity does not transcode media, create duplicate movies, patch HereSphere's EXE/PAK on disk, run a companion server, upload telemetry, or cut your grass.

## Features

- Compression cleanup with edge-aware **denoise, deband, deblock, and dering**.
- **NVIDIA RTX Video Super Resolution** when built locally with the NVIDIA RTX Video SDK.
- **NVIDIA RTX Video HDR**, independently controlled and currently experimental.
- **AMD FidelityFX FSR 1** EASU + RCAS spatial upscaling.
- **AMD FidelityFX CAS** native-resolution detail recovery.
- **Auto** mode with runtime fallback rather than blindly stacking sharpeners.
- Source-quality presets: Balanced, Compression Rescue, Blocky / Low Bitrate, Soft / Blurry, Cleanup Only, and Low-Res Upscale.
- Live INI reload and auto-applying desktop controls.
- 50/50 Split, Difference Heatmap, Flicker A/B, and a video-only Red Path Test.
- Exact-build signature gating. Unknown HereSphere builds **fail closed** instead of guessing inside a commercial game's render path. Guessing is exciting right up until it isn't.
- Local logs/status only. No telemetry.
- Performance architecture that caches repeated presentation binds, pools D3D11 resources, uses cleanup shader permutations, and samples GPU timings without deliberately stalling the GPU.


## Quick start

### 1. Install build prerequisites

You need:

- Windows 10/11 x64.
- Steam/Windows HereSphere.
- Visual Studio 2022 or Build Tools 2022 with **Desktop development with C++**.
- A Windows 10/11 SDK containing `fxc.exe`.
- CMake 3.25+.
- Git for the pinned FetchContent dependencies.

### 2. Download/clone the source and run

```powershell
.\install.bat
```

The default mode is **Auto**:

- complete local NVIDIA RTX Video SDK detected -> build **RTX** with VSR + HDR support;
- SDK absent/incomplete -> build **Universal** with Cleanup + FSR 1 + CAS.

The installer compiles locally and then copies only that local output into HereSphere.

### 3. Launch HereSphere normally

Use `Ctrl+Shift+C` to open **HereClarity Config**. Pressing it again restores/focuses the same control-panel process—no config-window breeding program.

## RTX VSR + HDR

The NVIDIA SDK is **not included in this repository**. Obtain the RTX Video SDK separately from NVIDIA under its own terms.

The easiest layout is:

```text
third_party\RTXVideoSDK\
├── include\
├── lib\Windows\x64\
└── bin\Windows\x64\rel\
    ├── nvngx_vsr.dll
    └── nvngx_truehdr.dll
```

Then use:

```powershell
.\install.bat -Mode RTX
```

You do **not** have to copy the SDK into the repository. Keep it wherever you want and point HereClarity at it:

```powershell
.\install.bat -Mode RTX -SdkDir "D:\SDKs\RTXVideoSDK"
```

For an RTX build, HereClarity requires the SDK headers/import library plus both x64 VSR and TrueHDR runtime DLLs. Those runtime DLLs are copied **from your local SDK into your local build/install only**. They are never added to the public repository by the installer.

See [`docs/CONFIGURATION.md`](docs/CONFIGURATION.md) for RTX SDK layout and runtime settings.

## Build-only commands

```powershell
.\build.bat                  # Auto: RTX if the local SDK is complete, otherwise Universal
.\build.bat -Mode Universal # force Cleanup + FSR 1 + CAS
.\build.bat -Mode RTX       # require local NVIDIA RTX Video SDK

.\build-universal.bat       # convenience alias
.\build-rtx.bat             # convenience alias
```

Build outputs live under:

```text
build\universal\bin\Release\
build\rtx\bin\Release\
```

An RTX build also stages your locally supplied `nvngx_vsr.dll` and `nvngx_truehdr.dll` beside the locally built proxy/config executable.

## Controls

- **Ctrl+Shift+E** — enhancement bypass / restore.
- **Ctrl+Shift+V** — cycle Auto -> RTX -> FSR1 -> CAS -> Off.
- **Ctrl+Shift+H** — toggle experimental RTX HDR.
- **Ctrl+Shift+P** — cycle Off -> Split -> Difference -> Flicker -> Off.
- **Ctrl+Shift+T** — video-only Red Path Test.
- **Ctrl+Shift+C** — open/focus HereClarity Config.

The config utility edits the live INI and shows the backend, detected input/output dimensions, processed-frame count, proof state, and the exact cleanup/detail settings loaded by the injected runtime.

### Unsupported HereSphere builds

HereClarity fingerprints the HereSphere Shipping EXE. If no compatible signature exists, the runtime refuses to install the private media-render hook.

The config panel explicitly reports:

```text
BLOCKED • UNSUPPORTED HERESPHERE BUILD
```

rather than pretending it is merely waiting for a video. This is intentional fail-closed behavior.

See [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) if this status appears unexpectedly.

## Proving that it actually did something

Different proof tools answer different questions:

- **Red Path Test** — does our replacement texture reach HereSphere at all?
- **50/50 Split** — source on one side, final enhanced output on the other.
- **Difference Heatmap** — where and how strongly did pixels change?
- **Flicker A/B** — alternate source/enhanced output to expose subtle changes.

Initialization messages alone do not count as success. When a real media frame is processed, `HereClarity.log` records `video enhancement active: ...`, `HereClarity.status.json` reports `activeBackend`, and `enhancedFrames` increments.

See [`docs/CONFIGURATION.md`](docs/CONFIGURATION.md) for proof-mode behavior and controls.

## Recommended defaults

Balanced starts deliberately moderate:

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

A 5760x2880 or 7680x3840 file can still be soft, blocky, ringy, banded, or bitrate-starved. Pixel count is not a moral virtue. HereClarity therefore treats **source quality** and **resolution** as different problems.

See [`docs/CONFIGURATION.md`](docs/CONFIGURATION.md) for presets and tuning guidance.

## Safe mode

Create an empty file beside `HereSphere-Win64-Shipping.exe`:

```text
HereClarity.disabled
```

On the next launch, the XInput proxy only forwards XInput and installs no graphics/media hooks.

## Uninstall

Close HereSphere and run the installed:

```text
uninstall-hereclarity.bat
```

or run `installer\uninstall.bat` from the source tree.

A pre-existing application-local XInput proxy is backed up and restored. The installer records the installed proxy hash; if another tool replaces `xinput1_3.dll` later, HereClarity leaves that newer file alone rather than confidently deleting somebody else's DLL. Manners matter.


## Documentation

Public user documentation is intentionally small:

- [`docs/CONFIGURATION.md`](docs/CONFIGURATION.md) — controls, presets, INI tuning, RTX SDK setup, HDR, and visual proof.
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — startup, compatibility, RTX fallback, image-quality, performance, and install-layout problems.


## Compatibility

The current profile targets the observed Windows Shipping build dated `2025-04-30`:

```text
SHA-256: a3c4528a2c5b39dc2fcc8aa4b7f2f91f29881533bee7aeb497f6b0d05d8938fa
Size:    72,582,144 bytes
```

Unknown builds are allowed to launch, but enhancement remains disabled until a verified signature is added. Compatibility work should start from exact-build evidence, not a hopeful pattern scan and a prayer.

## Validation / contributing

Cross-platform source checks:

```powershell
python tools\validate-source.py
```

Windows Universal build/shader check:

```powershell
.\build.bat -Mode Universal
```

RTX changes additionally require a real local SDK build and live GPU validation.

See [`CONTRIBUTING.md`](CONTRIBUTING.md), and [`AGENTS.md`](AGENTS.md).

## GitHub distribution policy

The public GitHub project contains **source, scripts, docs, signatures, and shaders**. It does not intentionally contain or publish:

- compiled HereClarity DLL/EXE binaries;
- NVIDIA RTX Video SDK headers, libraries, or runtime DLLs;
- HereSphere executables/PAKs/assets;
- private logs/status/media;
- user-specific paths or credentials.

GitHub tags/source archives may mark versions, but there is no workflow that builds and uploads an installable binary release. Users compile locally through `install.bat`.

## Important scope limitation

The current hook receives HereSphere's RGB media texture. It can perform spatial cleanup, FSR, CAS, and RTX processing, but it cannot reconstruct chroma directly from original NV12/P010 planes after conversion has already happened. A future earlier decoder hook could enable explicit chroma reconstruction or video-processor work. This project does not call an RGB post-filter “chroma reconstruction” just because marketing would be easier.

## Legal / project status

HereClarity is independent community software and is not affiliated with or endorsed by HereSphere LLC, AMD, NVIDIA, Valve, or Microsoft.

HereClarity is publicly **source-available under PolyForm Noncommercial License 1.0.0**. Third-party commercial use is not granted by the public license; see [`COMMERCIAL_USE.md`](COMMERCIAL_USE.md). Contributions use the additional grant in [`CONTRIBUTOR_LICENSE_AGREEMENT.md`](CONTRIBUTOR_LICENSE_AGREEMENT.md) so the project owner retains the ability to commercially use/license the complete project.

FidelityFX CAS/FSR 1 and MinHook remain under their own upstream licenses. NVIDIA SDK components remain under NVIDIA's terms and are supplied locally by the user. HereSphere binaries/assets are not included. See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

# Troubleshooting

## HereSphere will not start

1. Close HereSphere and SteamVR.
2. Create `HereClarity.disabled` beside `HereSphere-Win64-Shipping.exe`.
3. Launch HereSphere again.
4. If safe mode fixes the problem, review `HereClarity.log` and `HereClarity.status.json`.
5. Run the HereClarity uninstaller if needed.

## `BLOCKED • UNSUPPORTED HERESPHERE BUILD`

This is intentional fail-closed behavior. HereClarity fingerprints `HereSphere-Win64-Shipping.exe` and refuses to install its private media-render hook when the executable does not match a verified signature.

The currently included profile is:

```text
Observed build: 2025-04-30
SHA-256:       a3c4528a2c5b39dc2fcc8aa4b7f2f91f29881533bee7aeb497f6b0d05d8938fa
Size:          72,582,144 bytes
```

For a compatibility report, provide the HereSphere version/date, Shipping EXE SHA-256 + size, HereClarity version, and sanitized log/status files. **Do not upload the HereSphere executable or PAK.**

## Controller stopped working

If an application-local `xinput1_3.dll` existed before HereClarity was installed, the installer preserves it in `HereClarity.backup\xinput1_3.dll` and chains to it. On a clean HereSphere install with no pre-existing proxy, **the backup directory is not created**.

If controller behavior changes, report the installed proxy hashes and whether that backup file exists. Do not redistribute another mod's DLL unless its license permits it.

## Auto chose Universal even though I have the RTX Video SDK

Auto selects RTX only when the local SDK is complete enough to build and install VSR + HDR support. Required pieces include the RTX Video SDK headers, an x64 NGX import library, `nvngx_vsr.dll`, and `nvngx_truehdr.dll`.

Run:

```powershell
.\build.bat -Mode RTX
```

for a concrete missing-file report, or point the installer to the SDK explicitly:

```powershell
.\install.bat -Mode RTX -SdkDir "D:\SDKs\RTXVideoSDK"
```

## RTX was built, but FSR/CAS is active at runtime

A local build can contain RTX support while NVIDIA's runtime evaluation rejects a particular GPU/driver/texture/mode. With fallback enabled, HereClarity uses the universal path for that frame.

Check `HereClarity.status.json` for `rtxVsrAvailable`, `rtxHdrAvailable`, `activeBackend`, and `detail`.

## Auto selected CAS instead of FSR

This is normally intentional. Auto uses FSR only when the source/output policy calls for spatial upscaling. Already-large sources prefer native-resolution CAS rather than increasing pixel count simply because they can.

## Enhancement appears to do nothing

Initialization messages alone do not prove a media frame was processed. During playback:

- `HereClarity.status.json` should report an `activeBackend` and increasing `enhancedFrames`.
- `HereClarity.log` should eventually report `video enhancement active: ...`.
- Use **50/50 Split** or **Flicker A/B** to expose subtle changes.
- Use **Red Path Test** to verify that HereClarity is replacing the confirmed movie texture.
- Use **Obvious Effect Test** only as an intentionally excessive no-op check.

If Red Path Test affects the movie while HereSphere's UI stays normal, the media-texture path is being intercepted as intended.

## Universal backend unavailable

Check the log for shader compile errors. A normal local build should contain:

```text
HereClarity.shaders\
  Cleanup.hlsl
  FsrEasu.hlsl
  FsrRcas.hlsl
  Cas.hlsl
  ffx_a.h
  ffx_fsr1.h
  ffx_cas.h
```

Also verify `d3dcompiler_47.dll` is available through Windows and the GPU supports D3D11 compute shader model 5.0.

## Video looks over-sharpened

Reduce `CASStrength` first. For FSR, reduce `RCASStrength`. Avoid stacking strong HereSphere sharpening with strong HereClarity sharpening.

## Video looks waxy or too smooth

Lower `DenoiseStrength` (try `0.05`–`0.10`) or disable cleanup. Spatial cleanup cannot perfectly distinguish genuine skin/fabric texture from compression noise.

## Blockiness/ringing became more obvious

Sharpening can reveal defects that were hidden by softness. Try **Compression Rescue** or **Blocky / Low Bitrate**, lower CAS/RCAS, or increase cleanup conservatively before sharpening.

## Performance or VRAM problems

Try a smaller upscale, lower `MaxOutputWidth` / `MaxOutputHeight`, or use CAS at 1:1. Large VR textures require substantial working memory; FSR and cleanup may each need additional full-size surfaces.

## HDR looks wrong

Disable HDR and verify SDR detail enhancement first. RTX Video HDR is experimental. For a useful report include HMD/runtime, GPU/driver, whether the source is SDR/native HDR, source transfer/primaries if known, and relevant HereSphere HSP/image settings.

## PowerShell says `installer` is not recognized

`installer` is a directory, not a command. From the repository root use:

```powershell
.\install.bat
```

or:

```powershell
.\installer\install.bat
```

Both compile and install directly from source.

## Which build mode should I use?

Use Auto unless you are testing a specific backend:

```powershell
.\install.bat
```

Auto uses RTX when a complete local NVIDIA RTX Video SDK is detected; otherwise it builds Universal Cleanup + FSR 1 + CAS. Missing NVIDIA SDK files are not an error in Auto/Universal mode.

## What files/folders should a clean install create?

Beside `HereSphere-Win64-Shipping.exe`, a normal fresh HereClarity install should create the locally built proxy/config files plus:

- `HereClarity.shaders\` — required, populated shader/include files.
- `HereClarity.signatures\` — required, populated build-signature profiles.
- `HereClarity.ini` — settings.
- `HereClarity.install.json` — install ownership/hash metadata.
- `Uninstall-HereClarity.ps1` / `uninstall-hereclarity.bat` — uninstaller.

The runtime creates `HereClarity.log` and `HereClarity.status.json` as files when it runs. It does **not** need a `HereClarity.logs\` directory.

`HereClarity.backup\` is created **only** when a pre-existing application-local `xinput1_3.dll` actually has to be preserved.

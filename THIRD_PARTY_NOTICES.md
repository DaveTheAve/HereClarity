# Third-party software notices

HereClarity is distributed under the license in [`LICENSE`](LICENSE). Third-party components remain governed by their own licenses. This file is an attribution/license map and does not replace upstream notices contained in the fetched source or separately obtained SDKs.

## MinHook

- **Project:** MinHook — The Minimalistic x86/x64 API Hooking Library for Windows
- **Pinned/fetched version:** v1.3.4
- **Upstream:** `TsudaKageyu/minhook`
- **License:** BSD 2-Clause
- **Use:** native function/vtable detours.

The upstream license applies to the MinHook source fetched during the local build.

## AMD FidelityFX Super Resolution 1

- **Project:** FidelityFX Super Resolution 1 (FSR 1)
- **Pinned commit:** `a21ffb8f6c13233ba336352bdff293894c706575`
- **Upstream:** `GPUOpen-Effects/FidelityFX-FSR`
- **License:** MIT
- **Use:** EASU spatial upscaling and RCAS.

The upstream MIT license applies to the FSR source fetched during the local build.

## AMD FidelityFX Contrast Adaptive Sharpening

- **Project:** FidelityFX Contrast Adaptive Sharpening (CAS)
- **Pinned commit:** `9fabcc9a2c45f958aff55ddfda337e74ef894b7f`
- **Upstream:** `GPUOpen-Effects/FidelityFX-CAS`
- **License:** MIT
- **Use:** native-resolution detail recovery/sharpening.

The upstream MIT license applies to the CAS source fetched during the local build.

## NVIDIA RTX Video SDK / NGX

NVIDIA RTX Video SDK headers, libraries, samples, and runtime DLLs are **not included in this public repository and are not published by HereClarity through GitHub releases**.

RTX VSR/HDR support is compiled locally only when the user separately supplies an official NVIDIA RTX Video SDK under the terms accompanying that SDK. For a local RTX build, HereClarity copies `nvngx_vsr.dll` and `nvngx_truehdr.dll` from that user's SDK into that user's local build/install directory.

Do not commit NVIDIA SDK headers/libraries/runtime DLLs to this repository.

## HereSphere

HereSphere is **not bundled**. No HereSphere executable, PAK, saved library, extracted asset, encryption material, or user media is redistributed by this project. Compatibility signatures contain only the narrow byte patterns/hashes needed to identify explicitly supported builds.

## Windows / Direct3D

Windows, Direct3D 11, DXGI, Windows Media Foundation, Steam, and SteamVR are external platform/runtime components and are not redistributed by this source repository.

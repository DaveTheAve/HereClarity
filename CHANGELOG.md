# Changelog

## 0.5.0-alpha — Initial public Developer Preview

- Source-only GitHub distribution: users compile locally with `install.bat`; no precompiled HereClarity DLL/EXE package is published.
- Auto local builds select RTX when a complete user-supplied NVIDIA RTX Video SDK is available, otherwise Universal.
- RTX local builds support NVIDIA RTX Video Super Resolution and experimental RTX Video HDR; NVIDIA SDK/runtime files are never committed by HereClarity.
- Universal builds provide artifact cleanup, AMD FidelityFX FSR 1, and AMD FidelityFX CAS without requiring the NVIDIA SDK.
- Exact HereSphere build signatures fail closed on unsupported executables, and the control panel reports the blocked state explicitly.
- Source-quality presets include Balanced, Compression Rescue, Blocky / Low Bitrate, Soft / Blurry, Cleanup Only, and Low-Res Upscale.
- Visual proof includes 50/50 Split, Difference Heatmap, Flicker A/B, and a video-only Red Path Test.
- The hot path caches repeated presentation binds, separates enhancement/proof caches, pools D3D11 resources, uses tiled cleanup shader permutations, caches exact RTX failures, and exposes sampled nonblocking GPU timings.
- The installer backs up a pre-existing third-party application-local `xinput1_3.dll`, records ownership of the installed proxy, and restores the previous proxy only when safe to do so.
- Project documentation, CI, CodeQL, dependency review, issue templates, contributor guidance, licensing, and public-source hygiene checks are included for the initial GitHub publication.

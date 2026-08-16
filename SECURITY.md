# Security policy

## Supported versions

Security fixes target the latest public **HereClarity Developer Preview**. Older alpha builds are unsupported once a newer public preview is available.

## In-process risk model

HereClarity loads inside the HereSphere process through an application-local `xinput1_3.dll` proxy and installs D3D11/private-function hooks on a specifically validated build. Treat loader, hook, signature, shader, and installer changes as high impact.

The project intentionally:

- never patches the HereSphere executable or PAK on disk;
- never bypasses Steam licensing or DRM;
- fails closed for unknown private-function signatures;
- provides `HereClarity.disabled` safe mode;
- records the installed proxy hash and preserves/restores a pre-existing XInput proxy;
- ships no telemetry or outbound analytics client;
- ships no HereSphere executable, PAK, saved library, private media, or NVIDIA SDK payload.

## Reporting a vulnerability

Do **not** publish an exploitable issue with private media or proprietary HereSphere files attached. Use GitHub private vulnerability reporting when available, or contact the project maintainer privately.

Please include:

- HereClarity version;
- HereSphere Shipping EXE SHA-256;
- Windows version;
- GPU + driver;
- reproduction steps;
- whether the issue requires a malicious media file, local write access, or a modified DLL/config;
- a sanitized `HereClarity.status.json` and log excerpt when relevant.

Never upload HereSphere executables/PAKs, NVIDIA SDK files, or private video frames to a public issue.

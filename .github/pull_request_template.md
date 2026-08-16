## What changed?

## Why?

## Validation

- [ ] `python tools/validate-source.py`
- [ ] Universal Windows build + shader validation pass for native/HLSL changes
- [ ] RTX changes were also built/tested locally with the separately obtained NVIDIA SDK and supported hardware
- [ ] Installer changes were tested with direct source build/install and XInput backup/restoration
- [ ] No HereSphere executable/PAK/user media, NVIDIA SDK/runtime payload, or compiled HereClarity output was added
- [ ] Unknown-build fail-closed behavior is preserved
- [ ] Video enhancement still targets the confirmed presentation texture, not scene/UI surfaces
- [ ] Source alpha/masks remain preserved
- [ ] Ctrl+Shift+C still focuses one singleton control panel
- [ ] Hook/signature changes include exact-build evidence and live media validation

## Contribution license

- [ ] I have read and agree to `CONTRIBUTOR_LICENSE_AGREEMENT.md` for this Contribution.

## Build-signature changes (if applicable)

Shipping EXE SHA-256:
File size:
Pattern uniqueness verified:
Live desktop media-texture validation:
Live HMD validation:

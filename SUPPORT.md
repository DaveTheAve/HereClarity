# Support boundary

HereClarity is an unofficial **Developer Preview** for the Windows/Steam build of HereSphere.

## Explicitly supported HereSphere build

- Build date: 2025-04-30
- Shipping EXE size: 72,582,144 bytes
- SHA-256: `a3c4528a2c5b39dc2fcc8aa4b7f2f91f29881533bee7aeb497f6b0d05d8938fa`

Unknown builds intentionally fail closed instead of guessing at private function addresses.

## Before filing a bug

Include:

- HereClarity version;
- Shipping EXE SHA-256 (never the EXE itself);
- Windows version;
- GPU + driver;
- source resolution / codec / bit depth / HDR state when relevant;
- desktop vs HMD + runtime;
- sanitized `HereClarity.status.json`;
- the relevant sanitized portion of `HereClarity.log`.

Do not upload private media, HereSphere PAKs/executables, NVIDIA SDK/runtime files, credentials, or private paths you do not want public.

## Compatibility policy

Desktop playback is the fastest regression target. Every public tag candidate should also receive at least one real HMD/SteamVR smoke test. RTX VSR has been validated on a maintainer desktop configuration, but GPU/driver/source combinations remain compatibility-sensitive.

## GPU validation status

- **NVIDIA RTX:** desktop cleanup/proof and RTX VSR have live maintainer validation.
- **AMD / Intel:** Universal D3D11 cleanup/FSR/CAS is designed to be vendor-neutral, but hardware-specific compatibility should be treated as community validation until reported on real systems.

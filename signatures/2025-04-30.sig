# HereSphere Windows Shipping build observed 2025-04-30.
[Build]
Name=HereSphere Windows 2025-04-30
SHA256=a3c4528a2c5b39dc2fcc8aa4b7f2f91f29881533bee7aeb497f6b0d05d8938fa
FileSize=72582144

[MediaTextureRender]
# Broad FMediaTextureResource_Render entry used as a compatibility anchor and
# weak-candidate scope; the confirmed conversion/presentation hooks are authoritative.
Pattern=48 8B C4 55 57 41 55 48 8D 6C 24 80 48 81 EC 80 01 00 00 48 89 58 E0 48 89 70 D8 48 8B F1 4C 89 60 D0 48 8D 0D ?? ?? ?? ?? 4C 89 70 C8
Offset=0

[ConvertMedia]
# ConvertMedia branch called from FMediaTextureResource_Render.
Pattern=48 8B C4 55 53 56 57 41 54 41 55 41 56 41 57 48 8D A8 78 FC FF FF 48 81 EC 48 04 00 00
Offset=0

[AlternateConvert]
# Alternate media-conversion path selected for compatible samples/resources.
Pattern=48 89 5C 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E9 48 81 EC F0 00 00 00 4C 8B F1 45 0F B6 F9
Offset=0

[ExternalConvert]
# ConvertMedia_ExternalTexture branch.
Pattern=40 55 53 56 57 41 54 41 55 48 8D AC 24 38 FD FF FF 48 81 EC C8 03 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 90 02 00 00
Offset=0

[ConvertCore]
# Shared lower-level conversion helper reached by the normal/alternate paths.
Pattern=4C 8B DC 57 48 81 EC 10 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 C0 00 00 00 49 89 6B E8 48 8B F9
Offset=0

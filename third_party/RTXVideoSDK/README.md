# NVIDIA RTX Video SDK goes here

The SDK is **not redistributed** with HereClarity.

For an RTX-enabled source build, download the NVIDIA RTX Video SDK from NVIDIA Developer and extract the SDK contents directly into this directory so the layout resembles:

```text
third_party/RTXVideoSDK/
├── include/
│   ├── nvsdk_ngx.h
│   ├── nvsdk_ngx_defs_vsr.h
│   ├── nvsdk_ngx_helpers_vsr.h
│   ├── nvsdk_ngx_defs_truehdr.h
│   └── nvsdk_ngx_helpers_truehdr.h
├── lib/Windows/x64/
│   └── nvsdk_ngx_s.lib
└── bin/Windows/x64/rel/
    ├── nvngx_vsr.dll
    └── nvngx_truehdr.dll
```

Then run from the repository root:

```powershell
.\install.bat -Mode RTX
```

Do not commit NVIDIA SDK headers, libraries, or runtime binaries to the public source repository unless the exact SDK license explicitly permits the intended redistribution.

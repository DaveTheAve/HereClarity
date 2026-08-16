# AGENTS.md — guidance for coding agents and automated contributors

HereClarity injects into a commercial D3D11 media player.

## Project invariants

1. **Never patch HereSphere EXE/PAK files on disk.** Runtime hooks only.
2. **Unknown builds fail closed.** Do not turn signature misses into broad heuristic patching.
3. **Target the confirmed video presentation texture, not the scene/UI render target.** UI-wide enhancement is a regression.
4. **Preserve alpha.** Debug and enhancement passes must not destroy source alpha/masks.
5. **Do not stack sharpeners by default.** Exactly one detail backend after cleanup.
6. **High resolution does not imply high quality.** Cleanup/deblock/dering can be useful at native resolution; Auto must not blindly upscale 5K/6K/8K media.
7. **Red Test proves routing, not quality.** Split/Difference/Flicker and runtime counters are the proof tools for real cleanup.
8. **NVIDIA SDK/runtime files are local build inputs only.** Do not commit or publish them.
9. **GitHub distribution is source-only.** Do not add binary release/package workflows unless the project owner explicitly changes this policy.
10. **The control panel is singleton.** Ctrl+Shift+C focuses the existing window; never spawn duplicate config panels.
11. **Enhance each confirmed presentation generation at most once.** Repeated SRV binds for an unchanged decoded frame reuse the cached enhanced SRV.
12. **Proof is a separate cache layer.** Proof changes must not rerun base enhancement unnecessarily.
13. **Keep the hot SRV-bind path allocation-free.** Do not reintroduce per-bind heap vectors or transient resource creation.
14. **Cleanup + CAS fusion is deliberately excluded.** Do not fuse those passes unless explicitly requested and validated.
15. **Do not add telemetry.** Logs/status remain local unless the user shares them.

## Public-repository hygiene

Never commit:

- `HereSphere-Win64-Shipping.exe` or HereSphere PAKs;
- private logs/status/media frames;
- NVIDIA SDK headers/libs/runtime DLLs;
- `build/`, `dist/`, `.vs/`, `__pycache__/`, `*.pyc`;
- compiled HereClarity DLL/EXE outputs;
- machine-specific Steam/NAS paths or credentials.

## Validation expectations

For source changes:

```text
python tools/validate-source.py
```

For Windows/shader/build changes:

```text
.\build.bat -Mode Universal
```

RTX changes require a local SDK build plus live RTX hardware validation. Hook/signature changes require exact-build evidence and live media-texture validation.

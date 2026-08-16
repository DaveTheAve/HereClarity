# Contributing to HereClarity

Thanks for helping the tiny unpaid texture mechanic become a slightly more competent tiny unpaid texture mechanic.

## Before opening a pull request

1. Read `AGENTS.md` for project invariants and public-repository rules.
2. Run source validation:

   ```powershell
   python tools\validate-source.py
   ```

3. On Windows, build the Universal configuration and validate shaders:

   ```powershell
   .\build.bat -Mode Universal
   ```

4. RTX changes must also be tested with a separately obtained local NVIDIA RTX Video SDK and real supported hardware.
5. Installer changes must be tested for existing `xinput1_3.dll` backup/restoration and direct source-build installation.
6. Do not commit HereSphere executables/PAKs, saved libraries, logs, status files, private media frames, NVIDIA SDK files, compiled build outputs, or machine-specific paths.

## Contribution license grant

HereClarity uses the **PolyForm Noncommercial License 1.0.0** for public distribution. To keep the project owner able to use, license, and commercialize the complete project (including community contributions), contributions use the additional grant in `CONTRIBUTOR_LICENSE_AGREEMENT.md`.

By submitting a pull request, you confirm that you have read and agree to that contribution grant. The PR template contains an explicit checkbox.

## Pull-request expectations

- Keep changes focused.
- Bug fix -> add a regression/static validation check where practical.
- Hook/signature change -> include exact Shipping EXE SHA-256, file size, uniqueness evidence, and live render-path validation.
- Shader change -> run `tools\validate-shaders.ps1`.
- UI change -> test normal DPI plus at least 125%/150% Windows scaling.
- Installer change -> verify existing third-party `xinput1_3.dll` backup/restoration and ownership-safe uninstall behavior.
- Never broaden the unknown-build policy from fail-closed without explicit review.
- Do not treat Red Test alone as proof of cleanup quality; use Split/Difference/Flicker plus runtime counters.

## Bug reports

Use the issue forms. Sanitized `HereClarity.status.json` and log excerpts are vastly more useful than “it does nothing.”

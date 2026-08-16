#!/usr/bin/env python3
"""Fast cross-platform source/public-repository hygiene checks for HereClarity."""
from __future__ import annotations

import configparser
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
VERSION = (ROOT / "VERSION.txt").read_text(encoding="utf-8").strip()


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def text(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def exists(path: str) -> bool:
    return (ROOT / path).is_file()


def main() -> int:
    # Branding/version/build topology.
    cmake = text("CMakeLists.txt")
    require("project(HereClarity VERSION 0.5.0" in cmake, "CMake project/version mismatch")
    require(f'set(HCLR_DISPLAY_VERSION "{VERSION}")' in cmake, "display version mismatch")
    require("add_executable(HereClarityConfig" in cmake, "HereClarityConfig target missing")
    require("HereClarity.shaders" in cmake and "config/HereClarity.ini" in cmake,
            "runtime assets missing from CMake")

    presets = text("CMakePresets.json")
    require('"name": "universal"' in presets and '"name": "rtx"' in presets,
            "Universal/RTX CMake presets missing")
    require('"HCLR_WITH_NVIDIA_SDK": "OFF"' in presets and
            '"HCLR_WITH_NVIDIA_SDK": "ON"' in presets,
            "SDK build-mode split missing")
    require('"name": "dev"' not in presets and '"name": "release"' not in presets,
            "dev/release preset aliases should not exist")

    # Source-only distribution policy: binary release/package tools must stay absent.
    forbidden_release_files = [
        ".github/workflows/release.yml",
        "tools/package-release.ps1",
        "tools/release-rehearsal.ps1",
        "tools/validate-public-release.py",
        "tools/build-release.ps1",
        "build-release.bat",
    ]
    require(not [p for p in forbidden_release_files if (ROOT / p).exists()],
            "binary-release/package machinery reintroduced")

    ci = text(".github/workflows/ci.yml")
    require("cmake --fresh --preset universal" in ci and
            "cmake --build --preset universal" in ci,
            "Universal CI build missing")
    require("upload-artifact" not in ci and "package-release" not in ci,
            "CI must validate builds without publishing compiled artifacts")
    codeql = text(".github/workflows/codeql.yml")
    require("--preset universal" in codeql and "build\\universal" in codeql,
            "CodeQL still uses obsolete build preset/folder")
    require("github/codeql-action/init@v4" in codeql, "CodeQL workflow missing/current major not used")
    require("actions/dependency-review-action@v5" in text(".github/workflows/dependency-review.yml"),
            "dependency review workflow missing/current major not used")

    # Public tree must not contain compiled/private/proprietary payloads.
    forbidden_names = re.compile(
        r"HereSphere-Win64-Shipping\.exe$|HereSphere-WindowsNoEditor.*\.pak$|"
        r"nvngx_(?:vsr|truehdr)\.dll$|nvsdk_ngx.*\.(?:h|lib)$|"
        r"HereClarityConfig\.exe$|xinput1_3\.dll$|\.pdb$|\.zip$",
        re.IGNORECASE,
    )
    bad = [str(p.relative_to(ROOT)) for p in ROOT.rglob("*")
           if p.is_file() and forbidden_names.search(p.name)]
    require(not bad, f"compiled/proprietary/private payloads present: {bad}")
    for forbidden_dir in ("build", "dist", ".vs", "__pycache__"):
        require(not (ROOT / forbidden_dir).exists(), f"generated directory committed: {forbidden_dir}")

    # Build/install contract.
    builder = text("tools/Build-HereClarity.ps1")
    build_install = text("tools/Build-And-Install.ps1")
    installer = text("installer/Install-HereClarity.ps1")
    uninstaller = text("installer/Uninstall-HereClarity.ps1")
    require("ValidateSet('Auto','Universal','RTX')" in builder, "Auto/Universal/RTX modes missing")
    require("cmake --fresh --preset rtx" in builder and "cmake --fresh --preset universal" in builder,
            "build script must fresh-configure RTX/Universal presets")
    require("nvngx_vsr.dll" in builder and "nvngx_truehdr.dll" in builder and
            "Complete =" in builder,
            "RTX build must require/stage VSR + TrueHDR runtimes")
    require("hereclarity-last-build.json" in builder and "hereclarity-last-build.json" in build_install,
            "direct local build/install handoff missing")
    require("package" not in build_install.lower(),
            "Build-And-Install should not recreate a package/release layer")
    require("BuildDir" in installer and "payload" not in installer.lower(),
            "installer must consume direct local build output, not release payloads")
    require("proxySha256" in installer and "proxySha256" in uninstaller and "left untouched" in uninstaller,
            "safe XInput ownership/restore contract missing")
    require((ROOT / "build.bat").is_file() and (ROOT / "install.bat").is_file() and
            (ROOT / "build-universal.bat").is_file() and (ROOT / "build-rtx.bat").is_file(),
            "root build/install entry points missing")

    # Config defaults.
    cfg = configparser.ConfigParser()
    cfg.read(ROOT / "config/HereClarity.ini", encoding="utf-8")
    require(cfg.get("Enhancement", "Mode") == "Auto", "Auto must remain default")
    require(cfg.get("Enhancement", "Preset") == "Balanced", "Balanced preset must remain default")
    require(cfg.getboolean("Enhancement", "Cleanup"), "cleanup should default on")
    require(cfg.getfloat("Enhancement", "UpscaleScale") == 1.20, "unexpected default scale")
    require(cfg.getint("Enhancement", "AutoUpscaleMaxInputWidth") == 4096,
            "high-resolution Auto-upscale guard changed")
    require(not cfg.getboolean("Enhancement", "AllowHighResAutoUpscale"),
            "Auto must not upscale already-high-resolution media by default")
    require(not cfg.getboolean("Enhancement", "CleanupBeforeRTX"),
            "cleanup-before-RTX should remain opt-in")
    require(not cfg.getboolean("RTXVideo", "HDR"), "RTX HDR must default off")
    require(not cfg.getboolean("RTXVideo", "HDRExperimentalAcknowledged"),
            "HDR experimental acknowledgement must default off")
    require(cfg.get("Diagnostics", "ProofMode") == "Off", "proof must default off")

    # Runtime safety/proof/performance invariants.
    pipeline = text("src/mod/EnhancementPipeline.cpp")
    for needle in ("DetailChoice::Rtx", "DetailChoice::Fsr1", "DetailChoice::Cas", "Runtime fallback"):
        require(needle in pipeline, f"pipeline path missing: {needle}")
    require("ApplyCleanupAndCas" not in pipeline and "FusedCleanupCas" not in pipeline,
            "cleanup + CAS fusion was explicitly excluded")
    require("R16G16B16A16_FLOAT" in text("src/mod/FidelityFxBackend.cpp"),
            "universal working format changed")

    cleanup_shader = text("shaders/Cleanup.hlsl")
    for needle in ("groupshared float4 Tile", "GroupMemoryBarrierWithGroupSync",
                   "HCLR_ENABLE_DENOISE", "HCLR_ENABLE_DEBAND",
                   "HCLR_ENABLE_DEBLOCK", "HCLR_ENABLE_DERING"):
        require(needle in cleanup_shader, f"cleanup shader invariant missing: {needle}")
    proof_shader = text("shaders/Proof.hlsl")
    for needle in ("OriginalTexture", "ProcessedTexture", "DifferenceGain", "FlickerPhase"):
        require(needle in proof_shader, f"proof shader invariant missing: {needle}")
    debug_shader = text("shaders/DebugTint.hlsl")
    require("src.a" in debug_shader, "debug tint must preserve alpha")

    tracker = text("src/mod/MediaTextureTracker.cpp")
    tracker_h = text("src/mod/MediaTextureTracker.h")
    for needle in ("enhancementCacheHits_", "duplicatePresentationBinds_", "proofSerial_",
                   "lastEnhancedResource_"):
        require(needle in tracker or needle in tracker_h, f"frame/proof cache invariant missing: {needle}")
    status_cpp = text("src/mod/Status.cpp")
    for needle in ("presentationFrameGenerations", "enhancementEvaluations", "gpuProfileSamples", "gpuMs"):
        require(needle in status_cpp, f"performance status field missing: {needle}")

    mod = text("src/mod/Mod.cpp")
    require("cfg.knownBuildOnly" in mod and "graphics/media hooks were not installed" in mod,
            "unknown-build fail-closed path missing")
    config_ui = text("src/config/main.cpp")
    require("BLOCKED • UNSUPPORTED HERESPHERE BUILD" in config_ui and
            "if (!supportedBuild)" in config_ui,
            "unsupported-build UI must clearly report blocked enhancement")
    require("kConfigMutexName" in config_ui and "ERROR_ALREADY_EXISTS" in config_ui,
            "single-instance config guard missing")
    for preset in ("Balanced", "Compression Rescue", "Blocky / Low Bitrate",
                   "Soft / Blurry", "Cleanup Only", "Low-Res Upscale"):
        require(preset in config_ui, f"source preset missing: {preset}")

    # Signature/profile contract.
    signature = ROOT / "signatures/2025-04-30.sig"
    sig = configparser.ConfigParser()
    sig.read(signature, encoding="utf-8")
    require(sig.get("Build", "SHA256") ==
            "a3c4528a2c5b39dc2fcc8aa4b7f2f91f29881533bee7aeb497f6b0d05d8938fa",
            "supported build hash changed")
    require(sig.getint("Build", "FileSize") == 72_582_144, "supported build size changed")
    for section in ("MediaTextureRender", "ConvertMedia", "AlternateConvert", "ExternalConvert", "ConvertCore"):
        require(sig.has_section(section) and sig.get(section, "Pattern", fallback="").strip(),
                f"signature section/pattern missing: {section}")

    # Docs/governance expected for a public source repo.
    required = {
        "README.md", "CHANGELOG.md", "NOTICE.md", "LICENSE",
        "COMMERCIAL_USE.md", "CONTRIBUTOR_LICENSE_AGREEMENT.md", "THIRD_PARTY_NOTICES.md",
        "SECURITY.md", "CONTRIBUTING.md", "CODE_OF_CONDUCT.md", "SUPPORT.md", "AGENTS.md",
        "docs/CONFIGURATION.md", "docs/TROUBLESHOOTING.md",
        "docs/assets/hereclarity-hero.svg",
        "third_party/RTXVideoSDK/README.md", ".github/workflows/ci.yml",
        ".github/workflows/codeql.yml", ".github/workflows/dependency-review.yml",
        ".github/dependabot.yml",
    }
    missing = sorted(p for p in required if not exists(p))
    require(not missing, f"missing public files: {missing}")

    public_docs = sorted(p.name for p in (ROOT / "docs").glob("*.md"))
    require(public_docs == ["CONFIGURATION.md", "TROUBLESHOOTING.md"],
            f"docs/ must stay lean; unexpected public Markdown docs: {public_docs}")

    license_text = text("LICENSE")
    require("PolyForm Noncommercial License 1.0.0" in license_text and
            "Third-party commercial use is not licensed" in license_text,
            "public license/required notice missing")
    readme = text("README.md")
    require("GitHub distribution is source-only" in readme and
            "does not publish a precompiled" in readme and
            ".\\install.bat -Mode RTX -SdkDir" in readme,
            "README source-only/RTX-local-build guidance missing")

    print("HereClarity source validation: OK")
    print(f"  version: {VERSION}")
    print("  distribution: source-only; local build + direct install")
    print("  Auto: complete local RTX SDK -> RTX VSR/HDR; otherwise Universal")
    print("  unsupported HereSphere builds: fail closed + explicit BLOCKED UI")
    print("  public proprietary/compiled payloads: none")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)

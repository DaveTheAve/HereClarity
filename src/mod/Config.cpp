#include "Config.h"
#include <algorithm>

namespace hclr {
namespace {
std::wstring Read(const std::filesystem::path& p, const wchar_t* section,
                  const wchar_t* key, const wchar_t* fallback) {
  wchar_t buf[512]{};
  GetPrivateProfileStringW(section, key, fallback, buf,
                           static_cast<DWORD>(std::size(buf)), p.c_str());
  return buf;
}

bool Bool(const std::filesystem::path& p, const wchar_t* s, const wchar_t* k,
          bool d) {
  auto v = Read(p, s, k, d ? L"1" : L"0");
  std::transform(v.begin(), v.end(), v.begin(), ::towlower);
  return v == L"1" || v == L"true" || v == L"yes" || v == L"on";
}

int Int(const std::filesystem::path& p, const wchar_t* s, const wchar_t* k,
        int d) {
  auto v = Read(p, s, k, std::to_wstring(d).c_str());
  try { return std::stoi(v); } catch (...) { return d; }
}

float Float(const std::filesystem::path& p, const wchar_t* s,
            const wchar_t* k, float d) {
  auto v = Read(p, s, k, std::to_wstring(d).c_str());
  try { return std::stof(v); } catch (...) { return d; }
}

EnhancementMode ParseMode(std::wstring value) {
  std::transform(value.begin(), value.end(), value.begin(), ::towlower);
  if (value == L"rtx" || value == L"rtxvsr" || value == L"rtx_vsr") {
    return EnhancementMode::RtxVsr;
  }
  if (value == L"fsr" || value == L"fsr1" || value == L"fidelityfx") {
    return EnhancementMode::Fsr1;
  }
  if (value == L"cas" || value == L"clarity") {
    return EnhancementMode::Cas;
  }
  if (value == L"off" || value == L"none" || value == L"disabled") {
    return EnhancementMode::Off;
  }
  return EnhancementMode::Auto;
}

ProofMode ParseProofMode(std::wstring value) {
  std::transform(value.begin(), value.end(), value.begin(), ::towlower);
  if (value == L"split" || value == L"ab" || value == L"sidebyside") {
    return ProofMode::Split;
  }
  if (value == L"difference" || value == L"diff" || value == L"heatmap") {
    return ProofMode::Difference;
  }
  if (value == L"flicker" || value == L"blink") {
    return ProofMode::Flicker;
  }
  return ProofMode::Off;
}
}  // namespace

std::wstring EnhancementModeName(EnhancementMode mode) {
  switch (mode) {
    case EnhancementMode::RtxVsr: return L"RTX VSR";
    case EnhancementMode::Fsr1: return L"FidelityFX FSR 1";
    case EnhancementMode::Cas: return L"FidelityFX CAS";
    case EnhancementMode::Off: return L"Off";
    case EnhancementMode::Auto:
    default: return L"Auto";
  }
}

std::wstring ProofModeName(ProofMode mode) {
  switch (mode) {
    case ProofMode::Split: return L"50/50 Split";
    case ProofMode::Difference: return L"Difference Heatmap";
    case ProofMode::Flicker: return L"A/B Flicker";
    case ProofMode::Off:
    default: return L"Off";
  }
}

Config LoadConfig(const std::filesystem::path& p) {
  Config c;
  c.enabled = Bool(p, L"General", L"Enabled", c.enabled);
  c.knownBuildOnly = Bool(p, L"General", L"KnownBuildOnly", c.knownBuildOnly);
  c.hotkeys = Bool(p, L"General", L"Hotkeys", c.hotkeys);
  c.logLevel = Read(p, L"General", L"LogLevel", L"info");

  c.enhancementMode = ParseMode(
      Read(p, L"Enhancement", L"Mode", L"Auto"));
  c.preset = Read(p, L"Enhancement", L"Preset", L"Custom");
  c.fallbackOnUnavailable = Bool(
      p, L"Enhancement", L"FallbackOnUnavailable", c.fallbackOnUnavailable);
  c.cleanup = Bool(p, L"Enhancement", L"Cleanup", c.cleanup);
  c.cleanupBeforeRtx = Bool(
      p, L"Enhancement", L"CleanupBeforeRTX", c.cleanupBeforeRtx);
  c.denoiseStrength = std::clamp(
      Float(p, L"Enhancement", L"DenoiseStrength", c.denoiseStrength),
      0.0f, 1.0f);
  c.debandStrength = std::clamp(
      Float(p, L"Enhancement", L"DebandStrength", c.debandStrength),
      0.0f, 1.0f);
  c.deblockStrength = std::clamp(
      Float(p, L"Enhancement", L"DeblockStrength", c.deblockStrength),
      0.0f, 1.0f);
  c.deringStrength = std::clamp(
      Float(p, L"Enhancement", L"DeringStrength", c.deringStrength),
      0.0f, 1.0f);

  c.upscaleScale = std::clamp(
      Float(p, L"Enhancement", L"UpscaleScale", c.upscaleScale), 1.0f, 2.0f);
  c.casStrength = std::clamp(
      Float(p, L"Enhancement", L"CASStrength", c.casStrength), 0.0f, 1.0f);
  c.rcasStrength = std::clamp(
      Float(p, L"Enhancement", L"RCASStrength", c.rcasStrength), 0.0f, 1.0f);
  c.autoUpscaleMaxInputWidth = static_cast<unsigned>(std::clamp(
      Int(p, L"Enhancement", L"AutoUpscaleMaxInputWidth",
          static_cast<int>(c.autoUpscaleMaxInputWidth)), 640, 16384));
  c.allowHighResAutoUpscale = Bool(
      p, L"Enhancement", L"AllowHighResAutoUpscale",
      c.allowHighResAutoUpscale);
  c.maxOutputWidth = static_cast<unsigned>(std::clamp(
      Int(p, L"Enhancement", L"MaxOutputWidth",
          static_cast<int>(c.maxOutputWidth)), 640, 16384));
  c.maxOutputHeight = static_cast<unsigned>(std::clamp(
      Int(p, L"Enhancement", L"MaxOutputHeight",
          static_cast<int>(c.maxOutputHeight)), 360, 16384));
  c.maxProcessingFps = static_cast<unsigned>(std::clamp(
      Int(p, L"Enhancement", L"MaxProcessingFPS",
          static_cast<int>(c.maxProcessingFps)), 15, 240));
  c.bypassUniversalOnProbableHdr = Bool(
      p, L"Enhancement", L"BypassUniversalOnProbableHDR",
      c.bypassUniversalOnProbableHdr);

  c.proofMode = ParseProofMode(
      Read(p, L"Diagnostics", L"ProofMode", L"Off"));
  c.proofSplit = std::clamp(
      Float(p, L"Diagnostics", L"ProofSplit", c.proofSplit), 0.10f, 0.90f);
  c.differenceGain = std::clamp(
      Float(p, L"Diagnostics", L"DifferenceGain", c.differenceGain),
      1.0f, 64.0f);
  c.flickerMs = static_cast<unsigned>(std::clamp(
      Int(p, L"Diagnostics", L"FlickerMs", static_cast<int>(c.flickerMs)),
      100, 2000));
  c.debugRedTint = Bool(p, L"Diagnostics", L"RedTint", c.debugRedTint);
  c.debugRedTintStrength = std::clamp(
      Float(p, L"Diagnostics", L"RedTintStrength", c.debugRedTintStrength),
      0.05f, 0.90f);
  c.debugProbeUntrackedLargeTextures = Bool(
      p, L"Diagnostics", L"AggressiveWholeSceneProbe",
      c.debugProbeUntrackedLargeTextures);
  c.debugProbeMinWidth = static_cast<unsigned>(std::clamp(
      Int(p, L"Diagnostics", L"ProbeMinWidth",
          static_cast<int>(c.debugProbeMinWidth)), 640, 16384));
  c.debugProbeMinHeight = static_cast<unsigned>(std::clamp(
      Int(p, L"Diagnostics", L"ProbeMinHeight",
          static_cast<int>(c.debugProbeMinHeight)), 360, 16384));

  c.rtxVsr = Bool(p, L"RTXVideo", L"VSR", c.rtxVsr);
  c.vsrQuality = std::clamp(
      Int(p, L"RTXVideo", L"VSRQuality", c.vsrQuality), 1, 3);
  c.hdr = Bool(p, L"RTXVideo", L"HDR", c.hdr);
  c.hdrExperimentalAcknowledged = Bool(
      p, L"RTXVideo", L"HDRExperimentalAcknowledged",
      c.hdrExperimentalAcknowledged);
  c.autoBypassProbableHdr = Bool(
      p, L"RTXVideo", L"AutoBypassProbableHDR", c.autoBypassProbableHdr);
  c.hdrContrast = std::clamp(
      Int(p, L"RTXVideo", L"HDRContrast", c.hdrContrast), 0, 200);
  c.hdrSaturation = std::clamp(
      Int(p, L"RTXVideo", L"HDRSaturation", c.hdrSaturation), 0, 200);
  c.hdrMiddleGray = std::clamp(
      Int(p, L"RTXVideo", L"HDRMiddleGray", c.hdrMiddleGray), 10, 100);
  c.hdrPeakNits = static_cast<unsigned>(std::clamp(
      Int(p, L"RTXVideo", L"HDRPeakNits",
          static_cast<int>(c.hdrPeakNits)), 200, 10000));

  c.candidateTextureLimit = static_cast<unsigned>(std::clamp(
      Int(p, L"Advanced", L"CandidateTextureLimit",
          static_cast<int>(c.candidateTextureLimit)), 4, 128));
  c.configPollMs = static_cast<unsigned>(std::clamp(
      Int(p, L"Advanced", L"ConfigPollMs",
          static_cast<int>(c.configPollMs)), 50, 10000));
  c.statusWriteMs = static_cast<unsigned>(std::clamp(
      Int(p, L"Advanced", L"StatusWriteMs",
          static_cast<int>(c.statusWriteMs)), 250, 10000));
  return c;
}
}  // namespace hclr

#pragma once
#include "Common.h"

namespace hclr {

enum class EnhancementMode {
  Auto,
  RtxVsr,
  Fsr1,
  Cas,
  Off,
};

enum class ProofMode {
  Off,
  Split,
  Difference,
  Flicker,
};

std::wstring EnhancementModeName(EnhancementMode mode);
std::wstring ProofModeName(ProofMode mode);

struct Config {
  bool enabled = true;
  bool knownBuildOnly = true;
  bool hotkeys = true;
  std::wstring logLevel = L"info";

  // One detail-recovery mode is selected at a time. Auto prefers RTX VSR,
  // falls back to FSR 1 for modest upscaling, then CAS for already-large media.
  EnhancementMode enhancementMode = EnhancementMode::Auto;
  std::wstring preset = L"Balanced";
  bool fallbackOnUnavailable = true;
  bool cleanup = true;
  bool cleanupBeforeRtx = false;
  float denoiseStrength = 0.10f;
  float debandStrength = 0.08f;
  float deblockStrength = 0.10f;
  float deringStrength = 0.08f;
  float upscaleScale = 1.20f;
  float casStrength = 0.28f;
  float rcasStrength = 0.20f;
  unsigned autoUpscaleMaxInputWidth = 4096;
  bool allowHighResAutoUpscale = false;
  unsigned maxOutputWidth = 7680;
  unsigned maxOutputHeight = 4320;
  unsigned maxProcessingFps = 60;
  bool bypassUniversalOnProbableHdr = true;

  // Visual proof modes make subtle cleanup measurable without relying on
  // subjective memory. Split shows original/enhanced side by side, Difference
  // amplifies changed pixels, and Flicker alternates A/B.
  ProofMode proofMode = ProofMode::Off;
  float proofSplit = 0.50f;
  float differenceGain = 32.0f;
  unsigned flickerMs = 500;

  // End-to-end diagnostics. Red tint is intentionally extreme and runs as
  // the final video-texture pass so it proves HereSphere is sampling our
  // replacement texture. It is independent of the selected detail backend.
  bool debugRedTint = false;
  float debugRedTintStrength = 0.45f;
  // When the normal media-candidate lineage fails, RedTint can temporarily
  // probe large 2D SRVs on the desktop renderer. This is diagnostic-only.
  bool debugProbeUntrackedLargeTextures = false;
  unsigned debugProbeMinWidth = 1920;
  unsigned debugProbeMinHeight = 720;

  // NVIDIA remains optional. RTX VSR and RTX Video HDR are independent.
  bool rtxVsr = true;
  int vsrQuality = 3;
  bool hdr = false;
  bool hdrExperimentalAcknowledged = false;
  bool autoBypassProbableHdr = true;
  int hdrContrast = 100;
  int hdrSaturation = 100;
  int hdrMiddleGray = 50;
  unsigned hdrPeakNits = 1000;

  unsigned candidateTextureLimit = 16;
  unsigned configPollMs = 100;
  unsigned statusWriteMs = 1000;
};

Config LoadConfig(const std::filesystem::path& path);
}

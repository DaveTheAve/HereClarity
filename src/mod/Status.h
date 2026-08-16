#pragma once
#include "Common.h"

namespace hclr {
struct Status {
  std::wstring version;
  std::wstring buildHash;
  std::wstring buildName;
  std::wstring backend;
  std::wstring configuredMode;
  std::wstring configuredPreset;
  std::wstring proofMode;
  std::wstring activeBackend;
  std::wstring detail;

  bool supportedBuild = false;
  bool mediaHook = false;
  bool d3d11Hook = false;
  bool universalAvailable = false;
  bool rtxAvailable = false;
  bool rtxVsrAvailable = false;
  bool rtxHdrAvailable = false;
  bool cleanupConfigured = false;
  bool hdrConfigured = false;
  bool debugTintConfigured = false;
  bool proofConfigured = false;
  bool cleanupActive = false;
  bool fsrActive = false;
  bool casActive = false;
  bool vsrActive = false;
  bool hdrActive = false;
  bool debugTintActive = false;
  bool proofActive = false;
  bool hdrExperimental = true;

  float denoiseStrength = 0.0f;
  float debandStrength = 0.0f;
  float deblockStrength = 0.0f;
  float deringStrength = 0.0f;
  float clarityStrength = 0.0f;
  float upscaleScale = 1.0f;

  unsigned inputWidth = 0;
  unsigned inputHeight = 0;
  unsigned outputWidth = 0;
  unsigned outputHeight = 0;
  std::uint64_t enhancedFrames = 0;
  std::uint64_t bypassedFrames = 0;
  std::uint64_t proofFrames = 0;

  // Render-path diagnostics. These distinguish "hook installed" from the
  // media function actually executing, candidate resources being discovered,
  // and those resources ever being sampled later.
  std::uint64_t mediaRenderCalls = 0;
  std::uint64_t convertMediaCalls = 0;
  std::uint64_t alternateConvertCalls = 0;
  std::uint64_t externalConvertCalls = 0;
  std::uint64_t convertCoreCalls = 0;
  std::uint64_t videoProcessorBltCalls = 0;
  std::uint64_t psSrvBindCalls = 0;
  std::uint64_t vsSrvBindCalls = 0;
  std::uint64_t gsSrvBindCalls = 0;
  std::uint64_t hsSrvBindCalls = 0;
  std::uint64_t dsSrvBindCalls = 0;
  std::uint64_t csSrvBindCalls = 0;
  std::uint64_t targetContextSrvBinds = 0;
  std::uint64_t otherContextSrvBinds = 0;
  std::uint64_t executeCommandListCalls = 0;
  std::uint64_t srvBindsInMediaRender = 0;
  std::uint64_t srvBindsInConversion = 0;
  std::uint64_t d3dWritesInMediaRender = 0;
  std::uint64_t d3dWritesInConversion = 0;
  std::uint64_t uniqueCandidatesMarked = 0;
  std::uint64_t strongCandidatesMarked = 0;
  std::uint64_t candidateMatches = 0;
  std::uint64_t strongCandidateMatches = 0;
  std::uint64_t probeMatches = 0;
  std::uint64_t largeSrvObservations = 0;
  std::uint64_t largeArraySrvObservations = 0;
  std::uint64_t eligibleProbeObservations = 0;
  std::uint64_t solidRedReplacements = 0;
  std::uint64_t nonTargetCandidateMatches = 0;
  std::uint64_t decodedVideoSurfaces = 0;
  std::uint64_t videoPresentationMatches = 0;
  std::uint64_t videoTintFrames = 0;
  std::uint64_t mediaDevicePipelines = 0;

  // Free-performance diagnostics. These make it possible to verify that
  // repeated SRV binds reuse one enhanced frame and that GPU/resource work is
  // stable after warm-up rather than merely assuming the optimization worked.
  std::uint64_t presentationFrameGenerations = 0;
  std::uint64_t enhancementEvaluations = 0;
  std::uint64_t enhancementCacheHits = 0;
  std::uint64_t duplicatePresentationBinds = 0;
  std::uint64_t proofEvaluations = 0;
  std::uint64_t earlyEnhancements = 0;
  std::uint64_t lateEnhancements = 0;
  std::uint64_t resourceCreations = 0;
  std::uint64_t computeStateCaptures = 0;
  std::uint64_t rtxFailureCacheEntries = 0;
  std::uint64_t gpuProfileSamples = 0;
  unsigned cleanupPermutationMask = 0;
  double gpuTotalMs = 0.0;
  double gpuCleanupMs = 0.0;
  double gpuFsrMs = 0.0;
  double gpuCasMs = 0.0;
  double gpuRtxVsrMs = 0.0;
  double gpuRtxHdrMs = 0.0;
  double gpuProofMs = 0.0;
  double gpuDebugTintMs = 0.0;

  unsigned decodedVideoWidth = 0;
  unsigned decodedVideoHeight = 0;
  unsigned decodedVideoFormat = 0;
  unsigned presentationWidth = 0;
  unsigned presentationHeight = 0;
  unsigned presentationFormat = 0;
  unsigned probeWidth = 0;
  unsigned probeHeight = 0;
  unsigned probeFormat = 0;
  unsigned lastLargeWidth = 0;
  unsigned lastLargeHeight = 0;
  unsigned lastLargeFormat = 0;
  unsigned lastLargeArraySize = 0;
  unsigned lastLargeViewDimension = 0;
};

void UpdateStatus(const Status& status);
Status GetStatus();
void WriteStatusJson(const std::filesystem::path& path);
}

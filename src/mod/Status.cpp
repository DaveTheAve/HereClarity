#include "Status.h"
#include <fstream>

namespace hclr {
namespace {
std::mutex g_mutex;
Status g_status;

std::wstring Escape(std::wstring value) {
  std::wstring out;
  for (const wchar_t c : value) {
    if (c == L'"' || c == L'\\') out += L'\\';
    if (c == L'\n') out += L"\\n";
    else out += c;
  }
  return out;
}
}  // namespace

void UpdateStatus(const Status& status) {
  std::lock_guard lock(g_mutex);
  g_status = status;
}

Status GetStatus() {
  std::lock_guard lock(g_mutex);
  return g_status;
}

void WriteStatusJson(const std::filesystem::path& path) {
  const auto s = GetStatus();
  std::wofstream out(path, std::ios::trunc);
  if (!out) return;
#define BOOL_JSON(x) ((x) ? L"true" : L"false")
  out << L"{\n"
      << L"  \"version\": \"" << Escape(s.version) << L"\",\n"
      << L"  \"buildHash\": \"" << Escape(s.buildHash) << L"\",\n"
      << L"  \"buildName\": \"" << Escape(s.buildName) << L"\",\n"
      << L"  \"supportedBuild\": " << BOOL_JSON(s.supportedBuild) << L",\n"
      << L"  \"d3d11Hook\": " << BOOL_JSON(s.d3d11Hook) << L",\n"
      << L"  \"mediaHook\": " << BOOL_JSON(s.mediaHook) << L",\n"
      << L"  \"backend\": \"" << Escape(s.backend) << L"\",\n"
      << L"  \"configuredMode\": \"" << Escape(s.configuredMode) << L"\",\n"
      << L"  \"configuredPreset\": \"" << Escape(s.configuredPreset) << L"\",\n"
      << L"  \"proofMode\": \"" << Escape(s.proofMode) << L"\",\n"
      << L"  \"activeBackend\": \"" << Escape(s.activeBackend) << L"\",\n"
      << L"  \"universalAvailable\": " << BOOL_JSON(s.universalAvailable) << L",\n"
      << L"  \"rtxAvailable\": " << BOOL_JSON(s.rtxAvailable) << L",\n"
      << L"  \"rtxVsrAvailable\": " << BOOL_JSON(s.rtxVsrAvailable) << L",\n"
      << L"  \"rtxHdrAvailable\": " << BOOL_JSON(s.rtxHdrAvailable) << L",\n"
      << L"  \"cleanupConfigured\": " << BOOL_JSON(s.cleanupConfigured) << L",\n"
      << L"  \"hdrConfigured\": " << BOOL_JSON(s.hdrConfigured) << L",\n"
      << L"  \"debugTintConfigured\": " << BOOL_JSON(s.debugTintConfigured) << L",\n"
      << L"  \"proofConfigured\": " << BOOL_JSON(s.proofConfigured) << L",\n"
      << L"  \"cleanupActive\": " << BOOL_JSON(s.cleanupActive) << L",\n"
      << L"  \"fsrActive\": " << BOOL_JSON(s.fsrActive) << L",\n"
      << L"  \"casActive\": " << BOOL_JSON(s.casActive) << L",\n"
      << L"  \"vsrActive\": " << BOOL_JSON(s.vsrActive) << L",\n"
      << L"  \"hdrActive\": " << BOOL_JSON(s.hdrActive) << L",\n"
      << L"  \"debugTintActive\": " << BOOL_JSON(s.debugTintActive) << L",\n"
      << L"  \"proofActive\": " << BOOL_JSON(s.proofActive) << L",\n"
      << L"  \"hdrExperimental\": true,\n"
      << L"  \"settings\": {\n"
      << L"    \"denoise\": " << s.denoiseStrength << L",\n"
      << L"    \"deband\": " << s.debandStrength << L",\n"
      << L"    \"deblock\": " << s.deblockStrength << L",\n"
      << L"    \"dering\": " << s.deringStrength << L",\n"
      << L"    \"clarity\": " << s.clarityStrength << L",\n"
      << L"    \"upscale\": " << s.upscaleScale << L"\n"
      << L"  },\n"
      << L"  \"input\": [" << s.inputWidth << L"," << s.inputHeight << L"],\n"
      << L"  \"output\": [" << s.outputWidth << L"," << s.outputHeight << L"],\n"
      << L"  \"enhancedFrames\": " << s.enhancedFrames << L",\n"
      << L"  \"bypassedFrames\": " << s.bypassedFrames << L",\n"
      << L"  \"proofFrames\": " << s.proofFrames << L",\n"
      << L"  \"mediaRenderCalls\": " << s.mediaRenderCalls << L",\n"
      << L"  \"convertMediaCalls\": " << s.convertMediaCalls << L",\n"
      << L"  \"alternateConvertCalls\": " << s.alternateConvertCalls << L",\n"
      << L"  \"externalConvertCalls\": " << s.externalConvertCalls << L",\n"
      << L"  \"convertCoreCalls\": " << s.convertCoreCalls << L",\n"
      << L"  \"videoProcessorBltCalls\": " << s.videoProcessorBltCalls << L",\n"
      << L"  \"psSrvBindCalls\": " << s.psSrvBindCalls << L",\n"
      << L"  \"vsSrvBindCalls\": " << s.vsSrvBindCalls << L",\n"
      << L"  \"gsSrvBindCalls\": " << s.gsSrvBindCalls << L",\n"
      << L"  \"hsSrvBindCalls\": " << s.hsSrvBindCalls << L",\n"
      << L"  \"dsSrvBindCalls\": " << s.dsSrvBindCalls << L",\n"
      << L"  \"csSrvBindCalls\": " << s.csSrvBindCalls << L",\n"
      << L"  \"targetContextSrvBinds\": " << s.targetContextSrvBinds << L",\n"
      << L"  \"otherContextSrvBinds\": " << s.otherContextSrvBinds << L",\n"
      << L"  \"executeCommandListCalls\": " << s.executeCommandListCalls << L",\n"
      << L"  \"srvBindsInMediaRender\": " << s.srvBindsInMediaRender << L",\n"
      << L"  \"srvBindsInConversion\": " << s.srvBindsInConversion << L",\n"
      << L"  \"d3dWritesInMediaRender\": " << s.d3dWritesInMediaRender << L",\n"
      << L"  \"d3dWritesInConversion\": " << s.d3dWritesInConversion << L",\n"
      << L"  \"uniqueCandidatesMarked\": " << s.uniqueCandidatesMarked << L",\n"
      << L"  \"strongCandidatesMarked\": " << s.strongCandidatesMarked << L",\n"
      << L"  \"candidateMatches\": " << s.candidateMatches << L",\n"
      << L"  \"strongCandidateMatches\": " << s.strongCandidateMatches << L",\n"
      << L"  \"probeMatches\": " << s.probeMatches << L",\n"
      << L"  \"largeSrvObservations\": " << s.largeSrvObservations << L",\n"
      << L"  \"largeArraySrvObservations\": " << s.largeArraySrvObservations << L",\n"
      << L"  \"eligibleProbeObservations\": " << s.eligibleProbeObservations << L",\n"
      << L"  \"solidRedReplacements\": " << s.solidRedReplacements << L",\n"
      << L"  \"nonTargetCandidateMatches\": " << s.nonTargetCandidateMatches << L",\n"
      << L"  \"decodedVideoSurfaces\": " << s.decodedVideoSurfaces << L",\n"
      << L"  \"videoPresentationMatches\": " << s.videoPresentationMatches << L",\n"
      << L"  \"videoTintFrames\": " << s.videoTintFrames << L",\n"
      << L"  \"mediaDevicePipelines\": " << s.mediaDevicePipelines << L",\n"
      << L"  \"presentationFrameGenerations\": " << s.presentationFrameGenerations << L",\n"
      << L"  \"enhancementEvaluations\": " << s.enhancementEvaluations << L",\n"
      << L"  \"enhancementCacheHits\": " << s.enhancementCacheHits << L",\n"
      << L"  \"duplicatePresentationBinds\": " << s.duplicatePresentationBinds << L",\n"
      << L"  \"proofEvaluations\": " << s.proofEvaluations << L",\n"
      << L"  \"earlyEnhancements\": " << s.earlyEnhancements << L",\n"
      << L"  \"lateEnhancements\": " << s.lateEnhancements << L",\n"
      << L"  \"resourceCreations\": " << s.resourceCreations << L",\n"
      << L"  \"computeStateCaptures\": " << s.computeStateCaptures << L",\n"
      << L"  \"rtxFailureCacheEntries\": " << s.rtxFailureCacheEntries << L",\n"
      << L"  \"gpuProfileSamples\": " << s.gpuProfileSamples << L",\n"
      << L"  \"cleanupPermutationMask\": " << s.cleanupPermutationMask << L",\n"
      << L"  \"gpuMs\": {\n"
      << L"    \"total\": " << s.gpuTotalMs << L",\n"
      << L"    \"cleanup\": " << s.gpuCleanupMs << L",\n"
      << L"    \"fsr1\": " << s.gpuFsrMs << L",\n"
      << L"    \"cas\": " << s.gpuCasMs << L",\n"
      << L"    \"rtxVsr\": " << s.gpuRtxVsrMs << L",\n"
      << L"    \"rtxHdr\": " << s.gpuRtxHdrMs << L",\n"
      << L"    \"proof\": " << s.gpuProofMs << L",\n"
      << L"    \"debugTint\": " << s.gpuDebugTintMs << L"\n"
      << L"  },\n"
      << L"  \"decodedVideo\": [" << s.decodedVideoWidth << L"," << s.decodedVideoHeight
      << L"," << s.decodedVideoFormat << L"],\n"
      << L"  \"presentationTexture\": [" << s.presentationWidth << L","
      << s.presentationHeight << L"," << s.presentationFormat << L"],\n"
      << L"  \"probe\": [" << s.probeWidth << L"," << s.probeHeight
      << L"," << s.probeFormat << L"],\n"
      << L"  \"lastLargeSrv\": [" << s.lastLargeWidth << L","
      << s.lastLargeHeight << L"," << s.lastLargeFormat << L","
      << s.lastLargeArraySize << L"," << s.lastLargeViewDimension << L"],\n"
      << L"  \"detail\": \"" << Escape(s.detail) << L"\"\n"
      << L"}\n";
#undef BOOL_JSON
}
}  // namespace hclr

#include "Mod.h"

#include "BuildProfile.h"
#include "Config.h"
#include "D3D11Hooks.h"
#include "Hash.h"
#include "Hotkeys.h"
#include "IATHook.h"
#include "Log.h"
#include "MediaHook.h"
#include "MediaTextureTracker.h"
#include "Status.h"

#include <MinHook.h>
#include <thread>

namespace hclr {
namespace {
using D3D11CreateDeviceFn = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
    const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**,
    D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

D3D11CreateDeviceFn g_realCreateDevice = nullptr;

HRESULT WINAPI HookCreateDevice(
    IDXGIAdapter* adapter, D3D_DRIVER_TYPE driverType, HMODULE software,
    UINT flags, const D3D_FEATURE_LEVEL* levels, UINT levelCount,
    UINT sdkVersion, ID3D11Device** device, D3D_FEATURE_LEVEL* outputLevel,
    ID3D11DeviceContext** context) {
  const HRESULT result = g_realCreateDevice(
      adapter, driverType, software, flags, levels, levelCount, sdkVersion,
      device, outputLevel, context);
  if (SUCCEEDED(result) && device && *device && context && *context) {
    Mod::Instance().OnD3D11Ready(*device, *context);
  }
  return result;
}

std::filesystem::path ModulePath(HMODULE module) {
  wchar_t buffer[32768]{};
  const DWORD length = GetModuleFileNameW(
      module, buffer, static_cast<DWORD>(std::size(buffer)));
  return length ? std::filesystem::path(std::wstring(buffer, length))
                : std::filesystem::path{};
}

std::filesystem::path MainExecutable() {
  return ModulePath(GetModuleHandleW(nullptr));
}
}  // namespace

Mod& Mod::Instance() {
  static Mod instance;
  return instance;
}

void Mod::EarlyAttach(HMODULE proxy) {
  proxy_ = proxy;
  root_ = ModulePath(proxy).parent_path();
  if (std::filesystem::exists(root_ / L"HereClarity.disabled")) {
    OutputDebugStringW(
        L"HereClarity: disabled marker present; XInput forwarding only.\n");
    return;
  }

  void* original = nullptr;
  if (ReplaceImport(GetModuleHandleW(nullptr), "d3d11.dll",
                    "D3D11CreateDevice",
                    reinterpret_cast<void*>(HookCreateDevice), &original)) {
    g_realCreateDevice = reinterpret_cast<D3D11CreateDeviceFn>(original);
    OutputDebugStringW(L"HereClarity: early D3D11 IAT hook armed.\n");
  } else {
    OutputDebugStringW(
        L"HereClarity: unable to arm D3D11CreateDevice IAT hook.\n");
  }
}

void Mod::OnD3D11Ready(
    ID3D11Device* device, ID3D11DeviceContext* context) {
  std::call_once(runtimeOnce_, [this, device, context] {
    const auto ini = root_ / L"HereClarity.ini";
    InitLog(root_ / L"HereClarity.log");
    LogInfo(L"HereClarity {} starting", VersionW());

    const Config cfg = LoadConfig(ini);
    if (!cfg.enabled) {
      LogInfo(L"mod disabled in INI");
      return;
    }

    Status status;
    status.version = VersionW();
    status.configuredMode = EnhancementModeName(cfg.enhancementMode);
    status.configuredPreset = cfg.preset;
    status.proofMode = ProofModeName(cfg.proofMode);
    status.cleanupConfigured = cfg.cleanup;
    status.hdrConfigured = cfg.hdr;
    status.debugTintConfigured = cfg.debugRedTint;
    status.proofConfigured = cfg.proofMode != ProofMode::Off;
    status.denoiseStrength = cfg.denoiseStrength;
    status.debandStrength = cfg.debandStrength;
    status.deblockStrength = cfg.deblockStrength;
    status.deringStrength = cfg.deringStrength;
    status.clarityStrength = cfg.casStrength;
    status.upscaleScale = cfg.upscaleScale;

    const auto executable = MainExecutable();
    std::error_code sizeError;
    const auto executableSize = std::filesystem::file_size(
        executable, sizeError);
    status.buildHash = Sha256File(executable);
    const auto profile = FindBuildProfile(
        root_ / L"HereClarity.signatures", status.buildHash,
        sizeError ? 0 : executableSize);

    if (!profile && cfg.knownBuildOnly) {
      status.buildName = L"Unknown HereSphere build";
      status.detail =
          L"No matching media-render signature. KnownBuildOnly is enabled, "
          L"so graphics/media hooks were not installed.";
      LogWarn(L"unsupported HereSphere build hash {}", status.buildHash);
      UpdateStatus(status);
      WriteStatusJson(root_ / L"HereClarity.status.json");
      return;
    }

    const MH_STATUS minHook = MH_Initialize();
    if (minHook != MH_OK && minHook != MH_ERROR_ALREADY_INITIALIZED) {
      LogError(L"MinHook initialization failed ({})",
               static_cast<int>(minHook));
      status.detail = L"MinHook initialization failed.";
      UpdateStatus(status);
      WriteStatusJson(root_ / L"HereClarity.status.json");
      return;
    }

    Tracker().SetConfig(cfg);
    Tracker().Initialize(device, context, root_ / L"HereClarity.shaders");
    status.backend = Tracker().BackendName();
    status.universalAvailable = Tracker().UniversalAvailable();
    status.rtxAvailable = Tracker().RtxAvailable();
    status.rtxVsrAvailable = Tracker().RtxVsrAvailable();
    status.rtxHdrAvailable = Tracker().RtxHdrAvailable();
    status.d3d11Hook = InstallD3D11ContextHooks(context);

    if (profile) {
      status.supportedBuild = true;
      status.buildName = profile->name;
      status.mediaHook = InstallMediaRenderHook(*profile);
    } else {
      status.buildName = L"Unknown HereSphere build (diagnostic mode)";
      status.detail =
          L"No matching media-render signature; no media resources will be "
          L"marked until a compatible profile is added.";
      LogWarn(L"unsupported HereSphere build hash {}", status.buildHash);
    }

    UpdateStatus(status);
    WriteStatusJson(root_ / L"HereClarity.status.json");

    std::thread([root = root_, ini] {
      Config liveConfig = LoadConfig(ini);
      Tracker().SetConfig(liveConfig);
      auto lastConfig = std::chrono::steady_clock::now();
      auto lastStatus = lastConfig;
      for (;;) {
        const bool hotkeyChanged =
            liveConfig.hotkeys ? ProcessHotkeys(ini) : false;

        const auto now = std::chrono::steady_clock::now();
        if (hotkeyChanged ||
            now - lastConfig >=
                std::chrono::milliseconds(liveConfig.configPollMs)) {
          liveConfig = LoadConfig(ini);
          Tracker().SetConfig(liveConfig);
          lastConfig = now;
        }

        if (now - lastStatus >=
            std::chrono::milliseconds(liveConfig.statusWriteMs)) {
          auto status = GetStatus();
          const auto hooks = GetD3D11HookDiagnostics();
          const auto tracker = Tracker().Diagnostics();
          status.configuredMode = EnhancementModeName(liveConfig.enhancementMode);
          status.configuredPreset = liveConfig.preset;
          status.proofMode = ProofModeName(liveConfig.proofMode);
          status.debugTintConfigured = liveConfig.debugRedTint;
          status.proofConfigured = liveConfig.proofMode != ProofMode::Off;
          status.denoiseStrength = liveConfig.denoiseStrength;
          status.debandStrength = liveConfig.debandStrength;
          status.deblockStrength = liveConfig.deblockStrength;
          status.deringStrength = liveConfig.deringStrength;
          status.clarityStrength = liveConfig.casStrength;
          status.upscaleScale = liveConfig.upscaleScale;
          status.mediaRenderCalls = hooks.mediaRenderCalls;
          status.convertMediaCalls = hooks.convertMediaCalls;
          status.alternateConvertCalls = hooks.alternateConvertCalls;
          status.externalConvertCalls = hooks.externalConvertCalls;
          status.convertCoreCalls = hooks.convertCoreCalls;
          status.videoProcessorBltCalls = hooks.videoProcessorBltCalls;
          status.psSrvBindCalls = hooks.psSrvBindCalls;
          status.vsSrvBindCalls = hooks.vsSrvBindCalls;
          status.gsSrvBindCalls = hooks.gsSrvBindCalls;
          status.hsSrvBindCalls = hooks.hsSrvBindCalls;
          status.dsSrvBindCalls = hooks.dsSrvBindCalls;
          status.csSrvBindCalls = hooks.csSrvBindCalls;
          status.targetContextSrvBinds = hooks.targetContextSrvBinds;
          status.otherContextSrvBinds = hooks.otherContextSrvBinds;
          status.executeCommandListCalls = hooks.executeCommandListCalls;
          status.srvBindsInMediaRender = hooks.srvBindsInMediaRender;
          status.srvBindsInConversion = hooks.srvBindsInConversion;
          status.d3dWritesInMediaRender = hooks.d3dWritesInMediaRender;
          status.d3dWritesInConversion = hooks.d3dWritesInConversion;
          status.uniqueCandidatesMarked = tracker.uniqueCandidatesMarked;
          status.strongCandidatesMarked = tracker.strongCandidatesMarked;
          status.candidateMatches = tracker.candidateMatches;
          status.strongCandidateMatches = tracker.strongCandidateMatches;
          status.probeMatches = tracker.probeMatches;
          status.largeSrvObservations = tracker.largeSrvObservations;
          status.largeArraySrvObservations = tracker.largeArraySrvObservations;
          status.eligibleProbeObservations = tracker.eligibleProbeObservations;
          status.solidRedReplacements = tracker.solidRedReplacements;
          status.nonTargetCandidateMatches = tracker.nonTargetCandidateMatches;
          status.decodedVideoSurfaces = tracker.decodedVideoSurfaces;
          status.videoPresentationMatches = tracker.videoPresentationMatches;
          status.videoTintFrames = tracker.videoTintFrames;
          status.mediaDevicePipelines = tracker.mediaDevicePipelines;
          status.presentationFrameGenerations = tracker.presentationFrameGenerations;
          status.enhancementEvaluations = tracker.enhancementEvaluations;
          status.enhancementCacheHits = tracker.enhancementCacheHits;
          status.duplicatePresentationBinds = tracker.duplicatePresentationBinds;
          status.proofEvaluations = tracker.proofEvaluations;
          status.earlyEnhancements = tracker.earlyEnhancements;
          status.lateEnhancements = tracker.lateEnhancements;
          status.resourceCreations = tracker.resourceCreations;
          status.computeStateCaptures = tracker.computeStateCaptures;
          status.rtxFailureCacheEntries = tracker.rtxFailureCacheEntries;
          status.gpuProfileSamples = tracker.gpuProfileSamples;
          status.cleanupPermutationMask = tracker.cleanupPermutationMask;
          status.gpuTotalMs = tracker.gpuTotalMs;
          status.gpuCleanupMs = tracker.gpuCleanupMs;
          status.gpuFsrMs = tracker.gpuFsrMs;
          status.gpuCasMs = tracker.gpuCasMs;
          status.gpuRtxVsrMs = tracker.gpuRtxVsrMs;
          status.gpuRtxHdrMs = tracker.gpuRtxHdrMs;
          status.gpuProofMs = tracker.gpuProofMs;
          status.gpuDebugTintMs = tracker.gpuDebugTintMs;
          status.decodedVideoWidth = tracker.decodedVideoWidth;
          status.decodedVideoHeight = tracker.decodedVideoHeight;
          status.decodedVideoFormat = tracker.decodedVideoFormat;
          status.presentationWidth = tracker.presentationWidth;
          status.presentationHeight = tracker.presentationHeight;
          status.presentationFormat = tracker.presentationFormat;
          status.probeWidth = tracker.probeWidth;
          status.probeHeight = tracker.probeHeight;
          status.probeFormat = tracker.probeFormat;
          status.lastLargeWidth = tracker.lastLargeWidth;
          status.lastLargeHeight = tracker.lastLargeHeight;
          status.lastLargeFormat = tracker.lastLargeFormat;
          status.lastLargeArraySize = tracker.lastLargeArraySize;
          status.lastLargeViewDimension = tracker.lastLargeViewDimension;
          UpdateStatus(status);
          WriteStatusJson(root / L"HereClarity.status.json");
          lastStatus = now;
        }
        Sleep(50);
      }
    }).detach();
  });
}

}  // namespace hclr

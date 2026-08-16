#include "MediaTextureTracker.h"

#include "Log.h"
#include "Status.h"

#include <cmath>

namespace hclr {
namespace {

bool TextureDesc(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC& desc) {
  ComPtr<ID3D11Texture2D> texture;
  if (!resource || FAILED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) {
    return false;
  }
  texture->GetDesc(&desc);
  return true;
}

bool TextureDesc(ID3D11ShaderResourceView* view, D3D11_TEXTURE2D_DESC& desc) {
  if (!view) return false;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  return TextureDesc(resource.Get(), desc);
}

std::uint64_t SrvShapeKey(const D3D11_TEXTURE2D_DESC& desc,
                          const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) {
  // Diagnostic-only compact shape key; collisions merely suppress a log line.
  std::uint64_t key = desc.Width;
  key = key * 1315423911ull + desc.Height;
  key = key * 1315423911ull + static_cast<unsigned>(desc.Format);
  key = key * 1315423911ull + desc.ArraySize;
  key = key * 1315423911ull + static_cast<unsigned>(viewDesc.ViewDimension);
  key = key * 1315423911ull + static_cast<unsigned>(viewDesc.Format);
  return key;
}

}  // namespace

MediaTextureTracker& Tracker() {
  static MediaTextureTracker tracker;
  return tracker;
}

void MediaTextureTracker::Initialize(
    ID3D11Device* device, ID3D11DeviceContext* context,
    const std::filesystem::path& shaderRoot) {
  primaryDevice_ = device;
  primaryContext_ = context;
  shaderRoot_ = shaderRoot;
  candidates_.reserve(std::max<std::size_t>(16, cfg_.candidateTextureLimit));
  videoSignatures_.reserve(8);
  resourceGenerations_.reserve(64);
  extraPipelines_.reserve(4);
  pipeline_.Initialize(device, context, shaderRoot);
}

void MediaTextureTracker::SetConfig(const Config& cfg) {
  std::lock_guard lock(mutex_);
  const bool processingChanged =
      cfg_.enabled != cfg.enabled ||
      cfg_.enhancementMode != cfg.enhancementMode ||
      cfg_.fallbackOnUnavailable != cfg.fallbackOnUnavailable ||
      cfg_.cleanup != cfg.cleanup ||
      cfg_.cleanupBeforeRtx != cfg.cleanupBeforeRtx ||
      cfg_.denoiseStrength != cfg.denoiseStrength ||
      cfg_.debandStrength != cfg.debandStrength ||
      cfg_.deblockStrength != cfg.deblockStrength ||
      cfg_.deringStrength != cfg.deringStrength ||
      cfg_.upscaleScale != cfg.upscaleScale ||
      cfg_.casStrength != cfg.casStrength ||
      cfg_.rcasStrength != cfg.rcasStrength ||
      cfg_.autoUpscaleMaxInputWidth != cfg.autoUpscaleMaxInputWidth ||
      cfg_.allowHighResAutoUpscale != cfg.allowHighResAutoUpscale ||
      cfg_.maxOutputWidth != cfg.maxOutputWidth ||
      cfg_.maxOutputHeight != cfg.maxOutputHeight ||
      cfg_.maxProcessingFps != cfg.maxProcessingFps ||
      cfg_.bypassUniversalOnProbableHdr != cfg.bypassUniversalOnProbableHdr ||
      cfg_.debugRedTint != cfg.debugRedTint ||
      cfg_.debugRedTintStrength != cfg.debugRedTintStrength ||
      cfg_.debugProbeUntrackedLargeTextures !=
          cfg.debugProbeUntrackedLargeTextures ||
      cfg_.debugProbeMinWidth != cfg.debugProbeMinWidth ||
      cfg_.debugProbeMinHeight != cfg.debugProbeMinHeight ||
      cfg_.rtxVsr != cfg.rtxVsr ||
      cfg_.vsrQuality != cfg.vsrQuality ||
      cfg_.hdr != cfg.hdr ||
      cfg_.hdrExperimentalAcknowledged != cfg.hdrExperimentalAcknowledged ||
      cfg_.autoBypassProbableHdr != cfg.autoBypassProbableHdr ||
      cfg_.hdrContrast != cfg.hdrContrast ||
      cfg_.hdrSaturation != cfg.hdrSaturation ||
      cfg_.hdrMiddleGray != cfg.hdrMiddleGray ||
      cfg_.hdrPeakNits != cfg.hdrPeakNits;

  const bool proofChanged =
      cfg_.proofMode != cfg.proofMode ||
      cfg_.proofSplit != cfg.proofSplit ||
      cfg_.differenceGain != cfg.differenceGain ||
      cfg_.flickerMs != cfg.flickerMs;
  const bool changed = processingChanged || proofChanged ||
                       cfg_.preset != cfg.preset;

  const bool tintTurnedOff = cfg_.debugRedTint && !cfg.debugRedTint;
  cfg_ = cfg;
  debugRedActive_.store(cfg.debugRedTint, std::memory_order_relaxed);
  if (changed) ++configSerial_;
  if (processingChanged) ++processingSerial_;
  if (proofChanged) ++proofSerial_;

  if (changed) {
    LogInfo(
        L"live settings applied: preset={} mode={} cleanup={} denoise={:.0f}% "
        L"deband={:.0f}% deblock={:.0f}% dering={:.0f}% clarity={:.0f}% "
        L"upscale={:.2f}x proof={}",
        cfg_.preset, EnhancementModeName(cfg_.enhancementMode), cfg_.cleanup,
        cfg_.denoiseStrength * 100.0f, cfg_.debandStrength * 100.0f,
        cfg_.deblockStrength * 100.0f, cfg_.deringStrength * 100.0f,
        cfg_.casStrength * 100.0f, cfg_.upscaleScale,
        ProofModeName(cfg_.proofMode));
  }
  if (tintTurnedOff) {
    probeResource_.Reset();
    probeEnhanced_.Reset();
    probeScore_ = 0.0;
    probeWidth_ = probeHeight_ = 0;
    probeFormat_ = DXGI_FORMAT_UNKNOWN;
    probeLoggedActive_ = false;
    redViews_.clear();
  }
}

bool MediaTextureTracker::Same(ID3D11Resource* a, ID3D11Resource* b) const {
  // ID3D11View::GetResource returns the underlying ID3D11Resource interface.
  // Keep the hot-path comparison pointer-only; Transform can run millions of
  // times per minute and QueryInterface-based identity checks are too costly.
  return a == b;
}

MediaTextureTracker::Candidate* MediaTextureTracker::FindCandidateLocked(
    ID3D11Resource* resource) {
  for (auto& candidate : candidates_) {
    if (Same(candidate.resource.Get(), resource)) return &candidate;
  }
  return nullptr;
}

const MediaTextureTracker::Candidate* MediaTextureTracker::FindCandidateLocked(
    ID3D11Resource* resource) const {
  for (const auto& candidate : candidates_) {
    if (Same(candidate.resource.Get(), resource)) return &candidate;
  }
  return nullptr;
}

MediaTextureTracker::ResourceGeneration*
MediaTextureTracker::FindResourceGenerationLocked(ID3D11Resource* resource) {
  for (auto& item : resourceGenerations_) {
    if (Same(item.resource.Get(), resource)) return &item;
  }
  return nullptr;
}

const MediaTextureTracker::ResourceGeneration*
MediaTextureTracker::FindResourceGenerationLocked(
    ID3D11Resource* resource) const {
  for (const auto& item : resourceGenerations_) {
    if (Same(item.resource.Get(), resource)) return &item;
  }
  return nullptr;
}

std::uint64_t MediaTextureTracker::AdvanceResourceGenerationLocked(
    ID3D11Resource* resource) {
  if (!resource) return 0;
  auto* item = FindResourceGenerationLocked(resource);
  if (!item) {
    ResourceGeneration created;
    created.resource = resource;
    created.generation = 1;
    created.lastWriteMs = GetTickCount64();
    resourceGenerations_.push_back(std::move(created));
    // Keep a bounded LRU-style generation table. Long-lived presentation
    // surfaces are rewritten constantly and therefore stay resident even if a
    // video path also touches many short-lived intermediates.
    constexpr std::size_t kGenerationCacheLimit = 64;
    if (resourceGenerations_.size() > kGenerationCacheLimit) {
      auto lru = std::min_element(
          resourceGenerations_.begin(), resourceGenerations_.end(),
          [](const ResourceGeneration& a, const ResourceGeneration& b) {
            return a.lastWriteMs < b.lastWriteMs;
          });
      if (lru != resourceGenerations_.end()) resourceGenerations_.erase(lru);
    }
    return 1;
  }
  ++item->generation;
  item->lastWriteMs = GetTickCount64();
  return item->generation;
}

std::uint64_t MediaTextureTracker::ResourceGenerationLocked(
    ID3D11Resource* resource) const {
  const auto* item = FindResourceGenerationLocked(resource);
  return item ? item->generation : 0;
}

bool MediaTextureTracker::ProbableHdr(ID3D11Resource* resource) const {
  D3D11_TEXTURE2D_DESC desc{};
  if (!TextureDesc(resource, desc)) return false;
  return desc.Format == DXGI_FORMAT_P010 ||
         desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
}

bool MediaTextureTracker::IsPlanarVideoFormat(DXGI_FORMAT format) const {
  switch (format) {
    case DXGI_FORMAT_NV12:
    case DXGI_FORMAT_P010:
    case DXGI_FORMAT_P016:
    case DXGI_FORMAT_420_OPAQUE:
    case DXGI_FORMAT_YUY2:
    case DXGI_FORMAT_Y210:
    case DXGI_FORMAT_Y216:
    case DXGI_FORMAT_NV11:
      return true;
    default:
      return false;
  }
}

void MediaTextureTracker::ObserveDecodedVideoLocked(
    ID3D11ShaderResourceView* view, const D3D11_TEXTURE2D_DESC& desc) {
  if (!view || !IsPlanarVideoFormat(desc.Format) ||
      desc.Width < 640 || desc.Height < 360) {
    return;
  }

  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  ComPtr<ID3D11Device> device;
  if (!resource) return;
  resource->GetDevice(&device);
  if (!device) return;

  const ULONGLONG now = GetTickCount64();
  VideoSignature* signature = nullptr;
  for (auto& item : videoSignatures_) {
    if (item.device.Get() == device.Get()) {
      signature = &item;
      break;
    }
  }

  if (!signature) {
    VideoSignature item;
    item.device = device;
    item.width = desc.Width;
    item.height = desc.Height;
    item.sourceFormat = desc.Format;
    item.sourceResource = resource;
    item.generation = 1;
    item.lastSeenMs = now;
    videoSignatures_.push_back(std::move(item));
    signature = &videoSignatures_.back();
    ++decodedVideoSurfaces_;
    LogInfo(L"decoded video surface discovered: {}x{} format={} (planar/YUV)",
            desc.Width, desc.Height, static_cast<unsigned>(desc.Format));
  } else {
    const bool shapeChanged =
        signature->width != desc.Width || signature->height != desc.Height ||
        signature->sourceFormat != desc.Format;
    const bool sourceResourceChanged =
        signature->sourceResource &&
        !Same(signature->sourceResource.Get(), resource.Get());
    const bool streamGap = signature->lastSeenMs != 0 &&
                           now - signature->lastSeenMs > 250;
    const bool streamChanged = shapeChanged || streamGap;

    // Do not use elapsed time between YUV SRV binds as a frame clock. The same
    // decoded surface can be rebound repeatedly during one frame. A rotating
    // decoder surface is a useful fallback generation signal, while the exact
    // RGB presentation write generation is tracked separately at conversion
    // completion and takes priority once it exists.
    if (sourceResourceChanged && !streamChanged) {
      ++signature->generation;
    }

    if (streamChanged) {
      ++signature->generation;
      ++decodedVideoSurfaces_;
      if (signature->presentationResource) ++presentationRepins_;
      signature->presentationResource.Reset();
      signature->presentationView.Reset();
      signature->presentationContext.Reset();
      signature->presentationFormat = DXGI_FORMAT_UNKNOWN;
      signature->presentationViewFormat = DXGI_FORMAT_UNKNOWN;
      signature->presentationLastSeenMs = 0;

      for (auto& candidate : candidates_) {
        candidate.processed.Reset();
        candidate.enhanced.Reset();
        candidate.processedResult = {};
        candidate.finalResult = {};
        candidate.processedGeneration = 0;
        candidate.proofGeneration = 0;
        candidate.baseConfigSerial = 0;
        candidate.proofConfigSerial = 0;
        candidate.enhancedSerial = 0;
        candidate.configSerial = 0;
        candidate.lastEnhancedMs = 0;
        candidate.lastProofMs = 0;
        candidate.proofFlickerSide = -1;
      }
      lastEnhancedResource_.Reset();
      lastLoggedBackend_.clear();
      presentationWidth_ = 0;
      presentationHeight_ = 0;
      presentationFormat_ = 0;
      LogInfo(L"decoded video stream changed: {}x{} format={} reason={}{}; "
              L"unpinned presentation texture and cleared enhancement/proof caches",
              desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
              shapeChanged ? L"shape " : L"",
              streamGap ? L"decoder-gap" : L"");
    }
    signature->width = desc.Width;
    signature->height = desc.Height;
    signature->sourceFormat = desc.Format;
    signature->sourceResource = resource;
    signature->lastSeenMs = now;
  }

  decodedVideoWidth_ = desc.Width;
  decodedVideoHeight_ = desc.Height;
  decodedVideoFormat_ = static_cast<unsigned>(desc.Format);
}

bool MediaTextureTracker::IsVideoPresentationCandidateLocked(
    ID3D11ShaderResourceView* view, ID3D11Resource* resource,
    const D3D11_TEXTURE2D_DESC& desc,
    const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc,
    ID3D11DeviceContext* context,
    std::uint64_t& generation) {
  generation = 0;
  if (!view || !resource || IsPlanarVideoFormat(desc.Format) ||
      desc.Width < 640 || desc.Height < 360 ||
      desc.SampleDesc.Count != 1 ||
      (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0 ||
      (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0 ||
      viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
    return false;
  }

  ComPtr<ID3D11Device> device;
  resource->GetDevice(&device);
  if (!device) return false;
  const ULONGLONG now = GetTickCount64();

  const VideoSignature* matchedSignature = nullptr;
  for (const auto& signature : videoSignatures_) {
    if (signature.device.Get() != device.Get()) continue;
    if (signature.width != desc.Width || signature.height != desc.Height) continue;
    if (now - signature.lastSeenMs > 500) continue;
    matchedSignature = &signature;
    break;
  }
  if (!matchedSignature) {
    for (const auto& signature : videoSignatures_) {
      if (signature.width != desc.Width || signature.height != desc.Height) continue;
      if (now - signature.lastSeenMs > 100) continue;
      matchedSignature = &signature;
      break;
    }
  }
  if (!matchedSignature) return false;

  VideoSignature* mutableSignature = nullptr;
  for (auto& signature : videoSignatures_) {
    if (&signature == matchedSignature) {
      mutableSignature = &signature;
      break;
    }
  }
  if (!mutableSignature) return false;

  if (mutableSignature->presentationResource) {
    if (!Same(mutableSignature->presentationResource.Get(), resource)) {
      return false;
    }
  } else {
    const bool renderable = (desc.BindFlags & D3D11_BIND_RENDER_TARGET) != 0;
    const bool bgraPresentation =
        desc.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS &&
        (viewDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
         viewDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
    if (!renderable && !bgraPresentation) return false;

    mutableSignature->presentationResource = resource;
    mutableSignature->presentationFormat = desc.Format;
    mutableSignature->presentationViewFormat = viewDesc.Format;
    ++presentationPins_;
    LogInfo(L"video presentation texture PINNED: {}x{} resourceFormat={} "
            L"viewFormat={} bind=0x{:X}{}",
            desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
            static_cast<unsigned>(viewDesc.Format), desc.BindFlags,
            matchedSignature->device.Get() == device.Get()
                ? L"" : L" (cross-device dimension match)");
  }

  mutableSignature->presentationView = view;
  if (context) mutableSignature->presentationContext = context;
  mutableSignature->presentationLastSeenMs = now;

  // Exact presentation writes take priority over YUV source observations. This
  // is the generation used to decide whether the expensive enhancement chain
  // must run or whether the already-enhanced SRV can be returned immediately.
  const std::uint64_t writeGeneration = ResourceGenerationLocked(resource);
  generation = writeGeneration != 0 ? writeGeneration
                                    : std::max<std::uint64_t>(1, mutableSignature->generation);
  mutableSignature->generation = std::max(mutableSignature->generation, generation);

  ++videoPresentationMatches_;
  const bool changed =
      presentationWidth_ != desc.Width || presentationHeight_ != desc.Height ||
      presentationFormat_ != static_cast<unsigned>(desc.Format);
  presentationWidth_ = desc.Width;
  presentationHeight_ = desc.Height;
  presentationFormat_ = static_cast<unsigned>(desc.Format);
  if (changed) {
    LogInfo(L"video presentation texture identified: {}x{} resourceFormat={} "
            L"viewFormat={} bind=0x{:X}",
            desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
            static_cast<unsigned>(viewDesc.Format), desc.BindFlags);
  }
  return true;
}

EnhancementPipeline* MediaTextureTracker::PipelineForContextLocked(
    ID3D11DeviceContext* context) {
  if (!context) return &pipeline_;

  ComPtr<ID3D11Device> device;
  context->GetDevice(&device);
  if (!device) return &pipeline_;

  if (primaryDevice_ && device.Get() == primaryDevice_.Get()) {
    return &pipeline_;
  }

  for (auto& entry : extraPipelines_) {
    if (entry.device.Get() == device.Get()) return entry.pipeline.get();
  }

  PipelineEntry entry;
  entry.device = device;
  entry.context = context;
  entry.pipeline = std::make_unique<EnhancementPipeline>();
  const bool initialized =
      entry.pipeline->Initialize(device.Get(), context, shaderRoot_);
  LogInfo(L"{} enhancement pipeline for media D3D11 device=0x{:X} "
          L"context=0x{:X}",
          initialized ? L"initialized" : L"attempted",
          reinterpret_cast<std::uintptr_t>(device.Get()),
          reinterpret_cast<std::uintptr_t>(context));
  extraPipelines_.push_back(std::move(entry));
  return extraPipelines_.back().pipeline.get();
}

void MediaTextureTracker::EnforceLimitLocked() {
  while (candidates_.size() > cfg_.candidateTextureLimit) {
    // Weak candidates are disposable diagnostics; preserve the narrow
    // conversion/video-processor lineage as long as possible.
    auto weak = std::find_if(candidates_.begin(), candidates_.end(),
                             [](const Candidate& candidate) {
                               return candidate.strength == CandidateStrength::Weak;
                             });
    if (weak != candidates_.end()) {
      candidates_.erase(weak);
    } else {
      candidates_.erase(candidates_.begin());
    }
  }
}

void MediaTextureTracker::Mark(ID3D11Resource* resource,
                               CandidateStrength strength) {
  if (!resource) return;
  std::lock_guard lock(mutex_);
  if (auto* candidate = FindCandidateLocked(resource)) {
    ++candidate->serial;
    if (static_cast<unsigned>(strength) >
        static_cast<unsigned>(candidate->strength)) {
      const bool newlyStrong = candidate->strength == CandidateStrength::Weak &&
                               strength != CandidateStrength::Weak;
      candidate->strength = strength;
      if (newlyStrong) ++strongCandidatesMarked_;
      D3D11_TEXTURE2D_DESC desc{};
      if (TextureDesc(resource, desc)) {
        LogInfo(L"media candidate upgraded {}: {}x{} format={} array={} "
                L"bind=0x{:X}",
                strength == CandidateStrength::StrongOutput ? L"OUTPUT"
                                                            : L"SOURCE",
                desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
                desc.ArraySize, desc.BindFlags);
      }
    }
    return;
  }

  Candidate candidate;
  candidate.resource = resource;
  candidate.strength = strength;
  candidate.serial = 1;
  candidates_.push_back(std::move(candidate));
  ++uniqueCandidatesMarked_;
  if (strength != CandidateStrength::Weak) ++strongCandidatesMarked_;

  if (loggedCandidates_ < 16 || strength != CandidateStrength::Weak) {
    D3D11_TEXTURE2D_DESC desc{};
    if (TextureDesc(resource, desc)) {
      LogInfo(L"media candidate marked {}: {}x{} format={} array={} bind=0x{:X}",
              strength == CandidateStrength::StrongOutput ? L"OUTPUT" : (strength == CandidateStrength::StrongSource ? L"SOURCE" : L"weak"),
              desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
              desc.ArraySize, desc.BindFlags);
    } else {
      LogInfo(L"media candidate marked {}: non-Texture2D resource",
              strength == CandidateStrength::StrongOutput ? L"OUTPUT" : (strength == CandidateStrength::StrongSource ? L"SOURCE" : L"weak"));
    }
    ++loggedCandidates_;
  }

  EnforceLimitLocked();
}

void MediaTextureTracker::Propagate(ID3D11Resource* destination,
                                    ID3D11Resource* source) {
  if (!destination || !source) return;
  CandidateStrength strength = CandidateStrength::Weak;
  {
    std::lock_guard lock(mutex_);
    const auto* sourceCandidate = FindCandidateLocked(source);
    if (!sourceCandidate) return;
    strength = sourceCandidate->strength;
  }
  Mark(destination, strength);
}

bool MediaTextureTracker::IsTracked(ID3D11Resource* resource) const {
  if (!resource) return false;
  std::lock_guard lock(mutex_);
  return FindCandidateLocked(resource) != nullptr;
}

bool MediaTextureTracker::IsStrong(ID3D11Resource* resource) const {
  if (!resource) return false;
  std::lock_guard lock(mutex_);
  const auto* candidate = FindCandidateLocked(resource);
  return candidate && candidate->strength != CandidateStrength::Weak;
}

void MediaTextureTracker::ObserveSrvLocked(
    ID3D11ShaderResourceView* view, const D3D11_TEXTURE2D_DESC& desc,
    const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) {
  // Always watch decoded planar/YUV surfaces. This is the strongest runtime
  // fingerprint we have for the real movie path (NV12/P010/P016), and lets us
  // identify the same-size RGB presentation texture without tinting the UI.
  ObserveDecodedVideoLocked(view, desc);

  if (!cfg_.debugRedTint || desc.Width < 640 || desc.Height < 360) return;

  ++largeSrvObservations_;
  if (desc.ArraySize > 1 ||
      viewDesc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
    ++largeArraySrvObservations_;
  }
  lastLargeWidth_ = desc.Width;
  lastLargeHeight_ = desc.Height;
  lastLargeFormat_ = static_cast<unsigned>(desc.Format);
  lastLargeArraySize_ = desc.ArraySize;
  lastLargeViewDimension_ = static_cast<unsigned>(viewDesc.ViewDimension);

  const auto key = SrvShapeKey(desc, viewDesc);
  if (loggedLargeSrvs_ < 32 && loggedSrvShapes_.emplace(key, true).second) {
    LogInfo(L"desktop SRV inventory: {}x{} resourceFormat={} array={} "
            L"mips={} bind=0x{:X} viewDim={} viewFormat={}",
            desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
            desc.ArraySize, desc.MipLevels, desc.BindFlags,
            static_cast<unsigned>(viewDesc.ViewDimension),
            static_cast<unsigned>(viewDesc.Format));
    ++loggedLargeSrvs_;
  }
  (void)view;
}

bool MediaTextureTracker::ProbeEligible(
    ID3D11ShaderResourceView* view, D3D11_TEXTURE2D_DESC& desc,
    D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) const {
  if (!cfg_.debugRedTint || !cfg_.debugProbeUntrackedLargeTextures ||
      !TextureDesc(view, desc)) {
    return false;
  }
  view->GetDesc(&viewDesc);
  if (desc.Width < cfg_.debugProbeMinWidth ||
      desc.Height < cfg_.debugProbeMinHeight ||
      desc.SampleDesc.Count != 1 ||
      (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0) {
    return false;
  }

  // DebugTint.hlsl currently consumes a Texture2D. Inventory array/planar
  // views even when they cannot yet be substituted so the next trace tells us
  // exactly what shader shape is required.
  if (viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) return false;

  const double aspect = static_cast<double>(desc.Width) /
                        static_cast<double>(desc.Height);
  return aspect >= 1.25 && aspect <= 2.50;
}

double MediaTextureTracker::ProbeScore(
    const D3D11_TEXTURE2D_DESC& desc) const {
  const double pixels = static_cast<double>(desc.Width) * desc.Height;
  const double aspect = static_cast<double>(desc.Width) / desc.Height;
  const double targetDistance = std::min(
      std::abs(aspect - (16.0 / 9.0)), std::abs(aspect - 2.0));
  const double aspectBonus = (1.0 - std::min(1.0, targetDistance)) * 1.0e9;
  const double sourceBonus =
      (desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0 ? 2.0e9 : 0.0;
  return pixels + aspectBonus + sourceBonus;
}


bool MediaTextureTracker::DiagnosticRedEligible(
    const D3D11_TEXTURE2D_DESC& desc,
    const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) const {
  if (!cfg_.debugRedTint || !cfg_.debugProbeUntrackedLargeTextures) return false;
  if (desc.Width < cfg_.debugProbeMinWidth ||
      desc.Height < cfg_.debugProbeMinHeight ||
      (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0) {
    return false;
  }
  if (viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D &&
      viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
    return false;
  }
  const double aspect = static_cast<double>(desc.Width) /
                        static_cast<double>(desc.Height);
  return aspect >= 1.20 && aspect <= 3.00;
}

ComPtr<ID3D11ShaderResourceView> MediaTextureTracker::SolidRedViewLocked(
    ID3D11ShaderResourceView* input, const D3D11_TEXTURE2D_DESC& desc,
    const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) {
  ComPtr<ID3D11ShaderResourceView> none;
  if (!input) return none;
  if (viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D &&
      viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
    return none;
  }

  ComPtr<ID3D11Resource> resource;
  input->GetResource(&resource);
  ComPtr<ID3D11Device> device;
  if (!resource) return none;
  resource->GetDevice(&device);
  if (!device) return none;

  const unsigned arraySize =
      viewDesc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY
          ? std::max(1u, desc.ArraySize)
          : 1u;
  for (const auto& entry : redViews_) {
    if (entry.device.Get() == device.Get() &&
        entry.dimension == viewDesc.ViewDimension &&
        entry.arraySize == arraySize && entry.width == desc.Width &&
        entry.height == desc.Height && entry.view) {
      return entry.view;
    }
  }

  D3D11_TEXTURE2D_DESC redDesc{};
  // Match the source dimensions so shaders using Texture2D.Load with pixel
  // coordinates (including video-conversion shaders) still read red instead
  // of falling out of bounds on a 1x1 diagnostic texture.
  redDesc.Width = desc.Width;
  redDesc.Height = desc.Height;
  redDesc.MipLevels = 1;
  redDesc.ArraySize = arraySize;
  redDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  redDesc.SampleDesc.Count = 1;
  redDesc.Usage = D3D11_USAGE_IMMUTABLE;
  redDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

  constexpr std::uint32_t kOpaqueRed = 0xFF0000FFu;
  const std::size_t pixelsPerSlice =
      static_cast<std::size_t>(redDesc.Width) * redDesc.Height;
  std::vector<std::uint32_t> pixels(pixelsPerSlice * arraySize, kOpaqueRed);
  std::vector<D3D11_SUBRESOURCE_DATA> initial(arraySize);
  for (unsigned i = 0; i < arraySize; ++i) {
    initial[i].pSysMem = pixels.data() + pixelsPerSlice * i;
    initial[i].SysMemPitch = redDesc.Width * sizeof(std::uint32_t);
  }

  RedViewCacheEntry entry;
  entry.device = device;
  entry.dimension = viewDesc.ViewDimension;
  entry.arraySize = arraySize;
  entry.width = redDesc.Width;
  entry.height = redDesc.Height;
  if (FAILED(device->CreateTexture2D(&redDesc, initial.data(), &entry.texture)) ||
      !entry.texture) {
    LogWarn(L"diagnostic solid-red texture creation failed");
    return none;
  }

  D3D11_SHADER_RESOURCE_VIEW_DESC redView{};
  redView.Format = redDesc.Format;
  redView.ViewDimension = viewDesc.ViewDimension;
  if (viewDesc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
    redView.Texture2DArray.MostDetailedMip = 0;
    redView.Texture2DArray.MipLevels = 1;
    redView.Texture2DArray.FirstArraySlice = 0;
    redView.Texture2DArray.ArraySize = arraySize;
  } else {
    redView.Texture2D.MostDetailedMip = 0;
    redView.Texture2D.MipLevels = 1;
  }
  if (FAILED(device->CreateShaderResourceView(
          entry.texture.Get(), &redView, &entry.view)) ||
      !entry.view) {
    LogWarn(L"diagnostic solid-red SRV creation failed");
    return none;
  }
  redViews_.push_back(entry);
  return entry.view;
}

void MediaTextureTracker::PublishEnhancementStatus(
    ID3D11Resource* resource, const EnhanceResult& enhanced, bool probe,
    bool countSourceFrame) {
  auto status = GetStatus();
  status.configuredMode = EnhancementModeName(cfg_.enhancementMode);
  status.configuredPreset = cfg_.preset;
  status.proofMode = ProofModeName(cfg_.proofMode);
  status.cleanupConfigured = cfg_.cleanup;
  status.hdrConfigured = cfg_.hdr;
  status.debugTintConfigured = cfg_.debugRedTint;
  status.proofConfigured = cfg_.proofMode != ProofMode::Off;
  status.denoiseStrength = cfg_.denoiseStrength;
  status.debandStrength = cfg_.debandStrength;
  status.deblockStrength = cfg_.deblockStrength;
  status.deringStrength = cfg_.deringStrength;
  status.clarityStrength = cfg_.casStrength;
  status.upscaleScale = cfg_.upscaleScale;
  status.cleanupActive = enhanced.cleanupApplied;
  status.fsrActive = enhanced.fsrApplied;
  status.casActive = enhanced.casApplied;
  status.vsrActive = enhanced.vsrApplied;
  status.hdrActive = enhanced.hdrApplied;
  status.debugTintActive = enhanced.debugTintApplied;
  status.proofActive = enhanced.proofApplied;
  status.activeBackend = probe ? L"DEBUG RED TINT (desktop SRV probe)"
                               : enhanced.backend;
  status.detail = enhanced.detail;
  if (probe) {
    status.detail = L"Diagnostic fallback is probing an untracked large SRV.";
  }

  D3D11_TEXTURE2D_DESC inputDesc{};
  TextureDesc(resource, inputDesc);
  status.inputWidth = inputDesc.Width;
  status.inputHeight = inputDesc.Height;
  status.outputWidth = enhanced.outputWidth ? enhanced.outputWidth
                                            : inputDesc.Width;
  status.outputHeight = enhanced.outputHeight ? enhanced.outputHeight
                                               : inputDesc.Height;
  if (countSourceFrame) {
    if (enhanced.view) ++status.enhancedFrames;
    else ++status.bypassedFrames;
  }
  if (enhanced.proofApplied) ++status.proofFrames;
  UpdateStatus(status);
}

void MediaTextureTracker::ObserveVideoSource(
    ID3D11ShaderResourceView* input) {
  if (!input) return;
  D3D11_TEXTURE2D_DESC desc{};
  if (!TextureDesc(input, desc) || !IsPlanarVideoFormat(desc.Format) ||
      desc.Width < 640 || desc.Height < 360) {
    return;
  }
  std::lock_guard lock(mutex_);
  ObserveDecodedVideoLocked(input, desc);
}

EnhanceResult MediaTextureTracker::BuildFinalProofLocked(
    Candidate& media, ID3D11ShaderResourceView* input,
    EnhancementPipeline* pipeline, bool forceProof) {
  EnhanceResult final = media.processedResult;
  if (!pipeline || !input || cfg_.debugRedTint ||
      cfg_.proofMode == ProofMode::Off) {
    media.enhanced = media.processed;
    media.finalResult = final;
    media.proofGeneration = media.processedGeneration;
    media.proofConfigSerial = proofSerial_;
    return final;
  }

  const ULONGLONG now = GetTickCount64();
  const ULONGLONG flickerPeriod = std::max<ULONGLONG>(100, cfg_.flickerMs);
  const int flickerSide = cfg_.proofMode == ProofMode::Flicker
      ? ((now % flickerPeriod) < (flickerPeriod / 2) ? 0 : 1)
      : -1;
  const bool flickerDue =
      cfg_.proofMode == ProofMode::Flicker &&
      media.proofFlickerSide != flickerSide;
  const bool proofDue = forceProof || flickerDue ||
      media.proofGeneration != media.processedGeneration ||
      media.proofConfigSerial != proofSerial_;
  if (!proofDue) return media.finalResult;

  ID3D11ShaderResourceView* processed =
      media.processed ? media.processed.Get() : input;
  auto proof = pipeline->ApplyProof(input, processed, cfg_);
  ++proofEvaluations_;
  EnhancementPipeline::MergeResults(final, proof);
  media.finalResult = final;
  media.enhanced = final.view;
  media.proofGeneration = media.processedGeneration;
  media.proofConfigSerial = proofSerial_;
  media.lastProofMs = now;
  media.proofFlickerSide = flickerSide;
  return final;
}

EnhanceResult MediaTextureTracker::ProcessPresentationLocked(
    Candidate& media, ID3D11ShaderResourceView* input,
    ID3D11Resource* resource, std::uint64_t generation,
    ID3D11DeviceContext* context, const wchar_t* stageName,
    bool targetContext, bool early) {
  EnhanceResult final;
  if (!input || !resource) return final;
  generation = std::max<std::uint64_t>(1, generation);
  EnhancementPipeline* pipeline = PipelineForContextLocked(context);
  const bool newGeneration = media.processedGeneration != generation;
  const bool baseConfigChanged = media.baseConfigSerial != processingSerial_;
  const bool baseDue = media.processedGeneration == 0 || newGeneration ||
                       baseConfigChanged;

  if (baseDue) {
    ++enhancementEvaluations_;
    if (early) ++earlyEnhancements_;
    else ++lateEnhancements_;

    EnhanceResult base;
    if (cfg_.debugRedTint) {
      base = pipeline->DebugTintOnly(input, cfg_.debugRedTintStrength);
      if (base.view) {
        base.backend = L"DEBUG RED TINT (video only)";
        base.detail =
            L"Translucent red diagnostic applied only to the confirmed "
            L"video presentation texture.";
        ++videoTintFrames_;
      }
    } else {
      base = pipeline->EnhanceBase(input, cfg_, ProbableHdr(resource));
    }

    media.videoGeneration = generation;
    media.processedGeneration = generation;
    media.baseConfigSerial = processingSerial_;
    media.processedResult = base;
    media.processed = base.view;
    media.enhanced.Reset();
    media.finalResult = {};
    media.proofGeneration = 0;
    media.proofConfigSerial = 0;
    media.lastEnhancedMs = GetTickCount64();
    media.lastProofMs = 0;
    media.proofFlickerSide = -1;
    lastEnhancedResource_ = resource;

    final = BuildFinalProofLocked(media, input, pipeline, true);
    PublishEnhancementStatus(resource, final, false, newGeneration);

    D3D11_TEXTURE2D_DESC desc{};
    TextureDesc(resource, desc);
    if (final.view && !final.backend.empty() &&
        final.backend != lastLoggedBackend_) {
      LogInfo(L"video presentation enhancement active: {} {}x{} -> {}x{} "
              L"stage={} context={} generation={}{}",
              final.backend, desc.Width, desc.Height,
              final.outputWidth ? final.outputWidth : desc.Width,
              final.outputHeight ? final.outputHeight : desc.Height,
              stageName ? stageName : L"?",
              targetContext ? L"captured-immediate" : L"media/other",
              generation, early ? L" early" : L"");
      lastLoggedBackend_ = final.backend;
    } else if (!final.view) {
      auto status = GetStatus();
      if (status.bypassedFrames <= 3) {
        LogInfo(L"identified video presentation texture but enhancement "
                L"was bypassed: {}",
                final.detail.empty()
                    ? L"no backend produced an output"
                    : final.detail);
      }
    }
    return final;
  }

  ++enhancementCacheHits_;
  if (!early) ++duplicatePresentationBinds_;

  const ULONGLONG now = GetTickCount64();
  const ULONGLONG flickerPeriod = std::max<ULONGLONG>(100, cfg_.flickerMs);
  const int flickerSide = cfg_.proofMode == ProofMode::Flicker
      ? ((now % flickerPeriod) < (flickerPeriod / 2) ? 0 : 1)
      : -1;
  const bool proofDue =
      media.proofConfigSerial != proofSerial_ ||
      media.proofGeneration != media.processedGeneration ||
      (cfg_.proofMode == ProofMode::Flicker &&
       media.proofFlickerSide != flickerSide);
  if (proofDue) {
    final = BuildFinalProofLocked(media, input, pipeline, true);
    PublishEnhancementStatus(resource, final, false, false);
    return final;
  }
  return media.finalResult;
}

void MediaTextureTracker::CommitConvertedFrame(
    ID3D11Resource* resource, ID3D11DeviceContext* context,
    bool safeForEarlyProcessing) {
  if (!resource) return;
  std::lock_guard lock(mutex_);
  const std::uint64_t generation = AdvanceResourceGenerationLocked(resource);

  for (auto& signature : videoSignatures_) {
    if (!signature.presentationResource ||
        !Same(signature.presentationResource.Get(), resource)) {
      continue;
    }
    signature.generation = std::max(signature.generation, generation);
    ++presentationFrameGenerations_;

    Candidate* media = FindCandidateLocked(resource);
    if (!media) {
      Candidate candidate;
      candidate.resource = resource;
      candidate.strength = CandidateStrength::StrongOutput;
      candidate.serial = 1;
      candidate.videoGeneration = generation;
      candidates_.push_back(std::move(candidate));
      ++uniqueCandidatesMarked_;
      ++strongCandidatesMarked_;
      EnforceLimitLocked();
      media = FindCandidateLocked(resource);
    }

    ID3D11DeviceContext* processingContext =
        context ? context : signature.presentationContext.Get();

    // Early processing must preserve GPU command ordering. It is safe on the
    // captured immediate context, and on a context belonging to a distinct
    // media-owned D3D11 device (which gets its own pipeline). Do not dispatch
    // through the primary immediate context for a deferred/other context on the
    // *same* device: its preceding conversion commands may only have been
    // recorded, not executed yet. That path falls back to the normal SRV bind.
    bool orderingSafe = safeForEarlyProcessing && processingContext;
    if (orderingSafe && primaryDevice_ &&
        processingContext != primaryContext_.Get()) {
      ComPtr<ID3D11Device> processingDevice;
      processingContext->GetDevice(&processingDevice);
      if (processingDevice.Get() == primaryDevice_.Get()) orderingSafe = false;
    }

    if (orderingSafe && media && signature.presentationView) {
      ProcessPresentationLocked(
          *media, signature.presentationView.Get(), resource, generation,
          processingContext, L"conversion-complete",
          processingContext == primaryContext_.Get(), true);
    }
    return;
  }
}

ID3D11ShaderResourceView* MediaTextureTracker::Transform(
    ID3D11ShaderResourceView* input,
    ComPtr<ID3D11ShaderResourceView>& hold,
    bool* matchedCandidate, bool allowEnhancement,
    const wchar_t* stageName, bool targetContext,
    ID3D11DeviceContext* context) {
  if (matchedCandidate) *matchedCandidate = false;
  if (!input) return input;

  ComPtr<ID3D11Resource> resource;
  input->GetResource(&resource);
  D3D11_TEXTURE2D_DESC desc{};
  D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
  const bool hasTextureDesc = TextureDesc(resource.Get(), desc);
  if (hasTextureDesc) input->GetDesc(&viewDesc);

  std::lock_guard lock(mutex_);
  if (hasTextureDesc) ObserveSrvLocked(input, desc, viewDesc);

  // Strong runtime identification: pair the decoded planar YUV surface with one
  // pinned same-size RGB/BGRA presentation texture. Presentation writes carry a
  // real generation counter; duplicate shader binds reuse the cached enhanced
  // SRV without rerunning cleanup/RTX/CAS.
  std::uint64_t videoGeneration = 0;
  const bool videoPresentation =
      hasTextureDesc &&
      IsVideoPresentationCandidateLocked(
          input, resource.Get(), desc, viewDesc, context, videoGeneration);

  if (videoPresentation && allowEnhancement) {
    Candidate* media = FindCandidateLocked(resource.Get());
    if (!media) {
      Candidate candidate;
      candidate.resource = resource;
      candidate.strength = CandidateStrength::StrongOutput;
      candidate.serial = 1;
      candidate.videoGeneration = videoGeneration;
      candidates_.push_back(std::move(candidate));
      ++uniqueCandidatesMarked_;
      ++strongCandidatesMarked_;
      EnforceLimitLocked();
      media = FindCandidateLocked(resource.Get());
    }
    if (media) {
      if (matchedCandidate) *matchedCandidate = true;
      ++candidateMatches_;
      ++strongCandidateMatches_;
      ProcessPresentationLocked(
          *media, input, resource.Get(), videoGeneration, context,
          stageName, targetContext, false);
      hold = media->enhanced;
      return hold ? hold.Get() : input;
    }
  }

  // The old broad whole-scene Red Test remains available only when explicitly
  // enabled with AggressiveWholeSceneProbe=1. It is OFF by default now.
  // It can substitute an unmistakable 1x1 solid-red SRV on *any* D3D11
  // context/device that reaches one of our shader-stage hooks. This avoids
  // relying on the captured immediate context and makes the diagnostic useful
  // for Unreal deferred contexts and media-owned D3D11 devices.
  if (hasTextureDesc && DiagnosticRedEligible(desc, viewDesc)) {
    auto red = SolidRedViewLocked(input, desc, viewDesc);
    if (red) {
      hold = red;
      ++solidRedReplacements_;
      ++probeMatches_;
      if (matchedCandidate) *matchedCandidate = true;
      if (solidRedReplacements_ <= 8) {
        LogInfo(L"AGGRESSIVE RED TEST replacement: stage={} context={} {}x{} "
                L"resourceFormat={} array={} viewDim={} viewFormat={}",
                stageName ? stageName : L"?",
                targetContext ? L"captured-immediate" : L"other",
                desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
                desc.ArraySize, static_cast<unsigned>(viewDesc.ViewDimension),
                static_cast<unsigned>(viewDesc.Format));
      }
      auto status = GetStatus();
      status.debugTintConfigured = true;
      status.debugTintActive = true;
      status.activeBackend = L"DEBUG SOLID RED SRV PROBE";
      status.inputWidth = desc.Width;
      status.inputHeight = desc.Height;
      status.outputWidth = desc.Width;
      status.outputHeight = desc.Height;
      ++status.enhancedFrames;
      status.detail = L"Aggressive Red Test replaced a large shader resource view.";
      UpdateStatus(status);
      return hold.Get();
    }
  }

  // Once a real decoded planar-video fingerprint exists, broad render-target
  // candidates are diagnostics only. Enhancing them can hit HereSphere's scene/UI
  // render target (for example the 5000x3000 surface observed during desktop
  // testing), causing UI tinting and catastrophic duplicate processing. From this
  // point forward only the same-size RGB presentation texture paired with the
  // decoded YUV surface may be replaced.
  if (!videoSignatures_.empty()) {
    return input;
  }

  // Prefer strong candidates first even if weak candidates were discovered
  // earlier by the broad FMediaTextureResource_Render scope.
  Candidate* matched = nullptr;
  for (auto& candidate : candidates_) {
    if (candidate.strength == CandidateStrength::StrongOutput &&
        Same(candidate.resource.Get(), resource.Get())) {
      matched = &candidate;
      break;
    }
  }
  if (!matched) {
    const bool haveOutputCandidate = std::any_of(
        candidates_.begin(), candidates_.end(), [](const Candidate& candidate) {
          return candidate.strength == CandidateStrength::StrongOutput;
        });
    // Once a narrow conversion/video-processor output exists, do not let an
    // input decoder surface consume the one-replacement-per-bind budget.
    if (!haveOutputCandidate) {
      for (auto& candidate : candidates_) {
        if (Same(candidate.resource.Get(), resource.Get())) {
          matched = &candidate;
          break;
        }
      }
    }
  }

  if (matched) {
    if (matchedCandidate) *matchedCandidate = true;
    ++candidateMatches_;
    if (matched->strength != CandidateStrength::Weak) {
      ++strongCandidateMatches_;
    }
    if (candidateMatches_ == 1 || strongCandidateMatches_ == 1) {
      if (hasTextureDesc) {
        LogInfo(L"first {} media SRV rebound: {}x{} format={} array={} viewDim={}",
                matched->strength == CandidateStrength::StrongOutput
                    ? L"OUTPUT" : (matched->strength == CandidateStrength::StrongSource ? L"SOURCE" : L"tracked"),
                desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
                desc.ArraySize, static_cast<unsigned>(viewDesc.ViewDimension));
      } else {
        LogInfo(L"first tracked media SRV rebound");
      }
    }

    if (!allowEnhancement) {
      ++nonTargetCandidateMatches_;
      if (nonTargetCandidateMatches_ <= 4) {
        LogInfo(L"tracked media candidate sampled on non-target context at stage={}; "
                L"normal enhancement left unchanged (Red Test can still replace it)",
                stageName ? stageName : L"?");
      }
      return input;
    }

    if (matched->enhancedSerial != matched->serial ||
        matched->configSerial != configSerial_ ||
        !Same(lastEnhancedResource_.Get(), resource.Get())) {
      EnhancementPipeline* pipeline = PipelineForContextLocked(context);
      const auto enhanced = pipeline->Enhance(
          input, cfg_, ProbableHdr(resource.Get()));
      matched->enhanced = enhanced.view;
      lastEnhancedResource_ = resource;
      matched->enhancedSerial = matched->serial;
      matched->configSerial = configSerial_;
      PublishEnhancementStatus(resource.Get(), enhanced, false, true);

      if (enhanced.view && !enhanced.backend.empty() &&
          enhanced.backend != lastLoggedBackend_) {
        const auto status = GetStatus();
        LogInfo(L"video enhancement active: {} {}x{} -> {}x{}",
                enhanced.backend, desc.Width, desc.Height,
                status.outputWidth, status.outputHeight);
        lastLoggedBackend_ = enhanced.backend;
      } else if (!enhanced.view) {
        const auto status = GetStatus();
        if (status.enhancedFrames == 0 && status.bypassedFrames <= 3) {
          LogInfo(L"media frame matched but enhancement was bypassed: {}",
                  enhanced.detail.empty() ? L"no backend produced an output"
                                          : enhanced.detail);
        }
      }
    }
    hold = matched->enhanced;
    return hold ? hold.Get() : input;
  }

  D3D11_TEXTURE2D_DESC probeDesc{};
  D3D11_SHADER_RESOURCE_VIEW_DESC probeViewDesc{};
  if (ProbeEligible(input, probeDesc, probeViewDesc)) {
    ++eligibleProbeObservations_;
    const double score = ProbeScore(probeDesc);
    const bool sameProbe = Same(probeResource_.Get(), resource.Get());
    if (!probeResource_ || (!sameProbe && score > probeScore_)) {
      probeResource_ = resource;
      probeEnhanced_.Reset();
      probeScore_ = score;
      probeWidth_ = probeDesc.Width;
      probeHeight_ = probeDesc.Height;
      probeFormat_ = probeDesc.Format;
      probeLoggedActive_ = false;
      LogInfo(L"desktop red-tint probe selected untracked SRV: {}x{} "
              L"format={} array={} viewDim={} bind=0x{:X}",
              probeDesc.Width, probeDesc.Height,
              static_cast<unsigned>(probeDesc.Format), probeDesc.ArraySize,
              static_cast<unsigned>(probeViewDesc.ViewDimension),
              probeDesc.BindFlags);
    }

    if (Same(probeResource_.Get(), resource.Get())) {
      if (matchedCandidate) *matchedCandidate = true;
      ++probeMatches_;
      auto red = SolidRedViewLocked(input, probeDesc, probeViewDesc);
      EnhanceResult enhanced;
      enhanced.backend = L"DEBUG SOLID RED SRV PROBE";
      enhanced.view = red;
      enhanced.debugTintApplied = static_cast<bool>(red);
      enhanced.outputWidth = probeDesc.Width;
      enhanced.outputHeight = probeDesc.Height;
      if (!red) enhanced.detail = L"solid-red diagnostic SRV creation failed";
      probeEnhanced_ = red;
      PublishEnhancementStatus(resource.Get(), enhanced, true, true);
      if (enhanced.view && !probeLoggedActive_) {
        LogInfo(L"desktop red-tint probe ACTIVE on {}x{} format={}; "
                L"if this is the movie texture it must now appear red",
                probeDesc.Width, probeDesc.Height,
                static_cast<unsigned>(probeDesc.Format));
        probeLoggedActive_ = true;
      } else if (!enhanced.view && probeMatches_ <= 3) {
        LogWarn(L"desktop red-tint probe failed: {}",
                enhanced.detail.empty() ? L"debug shader produced no output"
                                        : enhanced.detail);
      }
      hold = probeEnhanced_;
      return hold ? hold.Get() : input;
    }
  }

  return input;
}

TrackerDiagnostics MediaTextureTracker::Diagnostics() const {
  std::lock_guard lock(mutex_);
  TrackerDiagnostics out;
  out.uniqueCandidatesMarked = uniqueCandidatesMarked_;
  out.strongCandidatesMarked = strongCandidatesMarked_;
  out.candidateMatches = candidateMatches_;
  out.strongCandidateMatches = strongCandidateMatches_;
  out.probeMatches = probeMatches_;
  out.largeSrvObservations = largeSrvObservations_;
  out.largeArraySrvObservations = largeArraySrvObservations_;
  out.eligibleProbeObservations = eligibleProbeObservations_;
  out.solidRedReplacements = solidRedReplacements_;
  out.nonTargetCandidateMatches = nonTargetCandidateMatches_;
  out.decodedVideoSurfaces = decodedVideoSurfaces_;
  out.videoPresentationMatches = videoPresentationMatches_;
  out.videoTintFrames = videoTintFrames_;
  out.mediaDevicePipelines = static_cast<std::uint64_t>(1 + extraPipelines_.size());

  out.presentationFrameGenerations = presentationFrameGenerations_;
  out.enhancementEvaluations = enhancementEvaluations_;
  out.enhancementCacheHits = enhancementCacheHits_;
  out.duplicatePresentationBinds = duplicatePresentationBinds_;
  out.proofEvaluations = proofEvaluations_;
  out.earlyEnhancements = earlyEnhancements_;
  out.lateEnhancements = lateEnhancements_;

  // Pipeline resource/state/profiler counters are per D3D11 device/context.
  // Aggregate them here so status.json gives one concise performance picture.
  auto collectPipeline = [&out](const EnhancementPipeline& pipeline) {
    out.resourceCreations += pipeline.ResourceCreations();
    out.computeStateCaptures += pipeline.StateCaptures();
    out.rtxFailureCacheEntries +=
        static_cast<std::uint64_t>(pipeline.RtxFailureCacheEntries());
    out.cleanupPermutationMask |= pipeline.CleanupPermutationMask();

    const auto gpu = pipeline.GpuProfile();
    out.gpuProfileSamples += gpu.samples;
    out.gpuTotalMs = std::max(out.gpuTotalMs, gpu.totalMs);
    out.gpuCleanupMs = std::max(out.gpuCleanupMs, gpu.cleanupMs);
    out.gpuFsrMs = std::max(out.gpuFsrMs, gpu.fsrMs);
    out.gpuCasMs = std::max(out.gpuCasMs, gpu.casMs);
    out.gpuRtxVsrMs = std::max(out.gpuRtxVsrMs, gpu.rtxVsrMs);
    out.gpuRtxHdrMs = std::max(out.gpuRtxHdrMs, gpu.rtxHdrMs);
    out.gpuProofMs = std::max(out.gpuProofMs, gpu.proofMs);
    out.gpuDebugTintMs = std::max(out.gpuDebugTintMs, gpu.debugTintMs);
  };
  collectPipeline(pipeline_);
  for (const auto& entry : extraPipelines_) {
    if (entry.pipeline) collectPipeline(*entry.pipeline);
  }

  out.decodedVideoWidth = decodedVideoWidth_;
  out.decodedVideoHeight = decodedVideoHeight_;
  out.decodedVideoFormat = decodedVideoFormat_;
  out.presentationWidth = presentationWidth_;
  out.presentationHeight = presentationHeight_;
  out.presentationFormat = presentationFormat_;
  out.probeWidth = probeWidth_;
  out.probeHeight = probeHeight_;
  out.probeFormat = static_cast<unsigned>(probeFormat_);
  out.lastLargeWidth = lastLargeWidth_;
  out.lastLargeHeight = lastLargeHeight_;
  out.lastLargeFormat = lastLargeFormat_;
  out.lastLargeArraySize = lastLargeArraySize_;
  out.lastLargeViewDimension = lastLargeViewDimension_;
  return out;
}

}  // namespace hclr

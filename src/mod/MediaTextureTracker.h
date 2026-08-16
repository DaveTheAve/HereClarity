#pragma once
#include "Common.h"
#include "EnhancementPipeline.h"

namespace hclr {

enum class CandidateStrength : unsigned {
  Weak = 0,
  StrongSource = 1,
  StrongOutput = 2,
};

struct TrackerDiagnostics {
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

  // Free-performance diagnostics.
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

class MediaTextureTracker {
 public:
  void Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                  const std::filesystem::path& shaderRoot);
  void SetConfig(const Config& cfg);
  void Mark(ID3D11Resource* resource,
            CandidateStrength strength = CandidateStrength::Weak);
  void Propagate(ID3D11Resource* destination, ID3D11Resource* source);
  bool IsTracked(ID3D11Resource* resource) const;
  bool IsStrong(ID3D11Resource* resource) const;
  void ObserveVideoSource(ID3D11ShaderResourceView* input);

  // Called when a media conversion/copy boundary has finished writing a
  // resource. This gives the presentation texture a true write generation,
  // avoiding repeated enhancement evaluations for duplicate SRV binds.
  void CommitConvertedFrame(ID3D11Resource* resource,
                            ID3D11DeviceContext* context,
                            bool safeForEarlyProcessing);

  ID3D11ShaderResourceView* Transform(
      ID3D11ShaderResourceView* input,
      ComPtr<ID3D11ShaderResourceView>& hold,
      bool* matchedCandidate = nullptr,
      bool allowEnhancement = true,
      const wchar_t* stageName = L"PS",
      bool targetContext = true,
      ID3D11DeviceContext* context = nullptr);

  TrackerDiagnostics Diagnostics() const;
  bool DebugRedActive() const {
    return debugRedActive_.load(std::memory_order_relaxed);
  }

  bool UniversalAvailable() const { return pipeline_.UniversalAvailable(); }
  bool RtxAvailable() const { return pipeline_.RtxAvailable(); }
  bool RtxVsrAvailable() const { return pipeline_.RtxVsrAvailable(); }
  bool RtxHdrAvailable() const { return pipeline_.RtxHdrAvailable(); }
  std::wstring BackendName() const { return pipeline_.BackendSummary(); }

 private:
  struct VideoSignature {
    ComPtr<ID3D11Device> device;
    unsigned width = 0;
    unsigned height = 0;
    DXGI_FORMAT sourceFormat = DXGI_FORMAT_UNKNOWN;
    ComPtr<ID3D11Resource> sourceResource;
    ComPtr<ID3D11Resource> presentationResource;
    ComPtr<ID3D11ShaderResourceView> presentationView;
    ComPtr<ID3D11DeviceContext> presentationContext;
    DXGI_FORMAT presentationFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT presentationViewFormat = DXGI_FORMAT_UNKNOWN;
    std::uint64_t generation = 0;
    ULONGLONG lastSeenMs = 0;
    ULONGLONG presentationLastSeenMs = 0;
  };

  struct ResourceGeneration {
    ComPtr<ID3D11Resource> resource;
    std::uint64_t generation = 0;
    ULONGLONG lastWriteMs = 0;
  };

  struct PipelineEntry {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::unique_ptr<EnhancementPipeline> pipeline;
  };

  struct Candidate {
    ComPtr<ID3D11Resource> resource;
    CandidateStrength strength = CandidateStrength::Weak;
    std::uint64_t serial = 0;
    std::uint64_t enhancedSerial = 0;  // generic/broad fallback path
    std::uint64_t configSerial = 0;  // generic fallback path
    std::uint64_t baseConfigSerial = 0;
    std::uint64_t proofConfigSerial = 0;
    std::uint64_t videoGeneration = 0;
    std::uint64_t processedGeneration = 0;
    std::uint64_t proofGeneration = 0;
    ULONGLONG lastEnhancedMs = 0;
    ULONGLONG lastProofMs = 0;
    int proofFlickerSide = -1;
    ComPtr<ID3D11ShaderResourceView> processed;
    ComPtr<ID3D11ShaderResourceView> enhanced;
    EnhanceResult processedResult;
    EnhanceResult finalResult;
  };

  Candidate* FindCandidateLocked(ID3D11Resource* resource);
  const Candidate* FindCandidateLocked(ID3D11Resource* resource) const;
  bool Same(ID3D11Resource* a, ID3D11Resource* b) const;
  bool ProbableHdr(ID3D11Resource* resource) const;
  bool IsPlanarVideoFormat(DXGI_FORMAT format) const;
  bool IsVideoPresentationCandidateLocked(
      ID3D11ShaderResourceView* view, ID3D11Resource* resource,
      const D3D11_TEXTURE2D_DESC& desc,
      const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc,
      ID3D11DeviceContext* context,
      std::uint64_t& generation);
  void ObserveDecodedVideoLocked(ID3D11ShaderResourceView* view,
                                 const D3D11_TEXTURE2D_DESC& desc);
  EnhancementPipeline* PipelineForContextLocked(ID3D11DeviceContext* context);
  bool ProbeEligible(ID3D11ShaderResourceView* view,
                     D3D11_TEXTURE2D_DESC& desc,
                     D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) const;
  double ProbeScore(const D3D11_TEXTURE2D_DESC& desc) const;
  void ObserveSrvLocked(ID3D11ShaderResourceView* view,
                        const D3D11_TEXTURE2D_DESC& desc,
                        const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc);
  void PublishEnhancementStatus(ID3D11Resource* resource,
                                const EnhanceResult& enhanced,
                                bool probe,
                                bool countSourceFrame = true);
  ComPtr<ID3D11ShaderResourceView> SolidRedViewLocked(
      ID3D11ShaderResourceView* input, const D3D11_TEXTURE2D_DESC& desc,
      const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc);
  bool DiagnosticRedEligible(const D3D11_TEXTURE2D_DESC& desc,
                             const D3D11_SHADER_RESOURCE_VIEW_DESC& viewDesc) const;
  void EnforceLimitLocked();

  ResourceGeneration* FindResourceGenerationLocked(ID3D11Resource* resource);
  const ResourceGeneration* FindResourceGenerationLocked(
      ID3D11Resource* resource) const;
  std::uint64_t AdvanceResourceGenerationLocked(ID3D11Resource* resource);
  std::uint64_t ResourceGenerationLocked(ID3D11Resource* resource) const;
  EnhanceResult ProcessPresentationLocked(
      Candidate& media, ID3D11ShaderResourceView* input,
      ID3D11Resource* resource, std::uint64_t generation,
      ID3D11DeviceContext* context, const wchar_t* stageName,
      bool targetContext, bool early);
  EnhanceResult BuildFinalProofLocked(
      Candidate& media, ID3D11ShaderResourceView* input,
      EnhancementPipeline* pipeline, bool forceProof);

  mutable std::mutex mutex_;
  std::vector<Candidate> candidates_;
  Config cfg_;
  std::atomic<bool> debugRedActive_{false};
  EnhancementPipeline pipeline_;
  ComPtr<ID3D11Device> primaryDevice_;
  ComPtr<ID3D11DeviceContext> primaryContext_;
  std::filesystem::path shaderRoot_;
  std::vector<PipelineEntry> extraPipelines_;
  std::vector<VideoSignature> videoSignatures_;
  std::vector<ResourceGeneration> resourceGenerations_;
  std::uint64_t configSerial_ = 1;
  std::uint64_t processingSerial_ = 1;
  std::uint64_t proofSerial_ = 1;
  ComPtr<ID3D11Resource> lastEnhancedResource_;
  std::wstring lastLoggedBackend_;

  ComPtr<ID3D11Resource> probeResource_;
  ComPtr<ID3D11ShaderResourceView> probeEnhanced_;
  double probeScore_ = 0.0;
  unsigned probeWidth_ = 0;
  unsigned probeHeight_ = 0;
  DXGI_FORMAT probeFormat_ = DXGI_FORMAT_UNKNOWN;
  bool probeLoggedActive_ = false;

  struct RedViewCacheEntry {
    ComPtr<ID3D11Device> device;
    D3D11_SRV_DIMENSION dimension = D3D11_SRV_DIMENSION_UNKNOWN;
    unsigned arraySize = 1;
    unsigned width = 0;
    unsigned height = 0;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
  };
  std::vector<RedViewCacheEntry> redViews_;

  std::uint64_t uniqueCandidatesMarked_ = 0;
  std::uint64_t strongCandidatesMarked_ = 0;
  std::uint64_t candidateMatches_ = 0;
  std::uint64_t strongCandidateMatches_ = 0;
  std::uint64_t probeMatches_ = 0;
  std::uint64_t largeSrvObservations_ = 0;
  std::uint64_t largeArraySrvObservations_ = 0;
  std::uint64_t eligibleProbeObservations_ = 0;
  std::uint64_t solidRedReplacements_ = 0;
  std::uint64_t nonTargetCandidateMatches_ = 0;
  std::uint64_t decodedVideoSurfaces_ = 0;
  std::uint64_t videoPresentationMatches_ = 0;
  std::uint64_t videoTintFrames_ = 0;
  std::uint64_t presentationPins_ = 0;
  std::uint64_t presentationRepins_ = 0;
  std::uint64_t presentationFrameGenerations_ = 0;
  std::uint64_t enhancementEvaluations_ = 0;
  std::uint64_t enhancementCacheHits_ = 0;
  std::uint64_t duplicatePresentationBinds_ = 0;
  std::uint64_t proofEvaluations_ = 0;
  std::uint64_t earlyEnhancements_ = 0;
  std::uint64_t lateEnhancements_ = 0;
  unsigned decodedVideoWidth_ = 0;
  unsigned decodedVideoHeight_ = 0;
  unsigned decodedVideoFormat_ = 0;
  unsigned presentationWidth_ = 0;
  unsigned presentationHeight_ = 0;
  unsigned presentationFormat_ = 0;
  unsigned lastLargeWidth_ = 0;
  unsigned lastLargeHeight_ = 0;
  unsigned lastLargeFormat_ = 0;
  unsigned lastLargeArraySize_ = 0;
  unsigned lastLargeViewDimension_ = 0;
  unsigned loggedCandidates_ = 0;
  unsigned loggedLargeSrvs_ = 0;
  std::unordered_map<std::uint64_t, bool> loggedSrvShapes_;
};

MediaTextureTracker& Tracker();

}  // namespace hclr

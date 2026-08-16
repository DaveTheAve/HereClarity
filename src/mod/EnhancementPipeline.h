#pragma once
#include "Common.h"
#include "Config.h"
#include "EnhancementTypes.h"
#include "FidelityFxBackend.h"
#include "GpuProfiler.h"
#include "RtxVideoBackend.h"

namespace hclr {

class EnhancementPipeline {
 public:
  bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                  const std::filesystem::path& shaderRoot);

  // Base processing deliberately excludes A/B proof. MediaTextureTracker caches
  // this result per decoded frame generation, so Flicker can redraw only the
  // cheap proof pass without rerunning cleanup/CAS/FSR/RTX.
  EnhanceResult EnhanceBase(ID3D11ShaderResourceView* input,
                            const Config& cfg, bool probableHdr);
  EnhanceResult ApplyProof(ID3D11ShaderResourceView* original,
                           ID3D11ShaderResourceView* processed,
                           const Config& cfg);
  EnhanceResult Enhance(ID3D11ShaderResourceView* input,
                        const Config& cfg, bool probableHdr);
  EnhanceResult DebugTintOnly(ID3D11ShaderResourceView* input,
                              float strength = 0.45f);
  void Shutdown();

  bool UniversalAvailable() const { return universal_.Available(); }
  bool RtxAvailable() const { return rtx_.Available(); }
  bool RtxVsrAvailable() const { return rtx_.VsrAvailable(); }
  bool RtxHdrAvailable() const { return rtx_.HdrAvailable(); }
  std::wstring BackendSummary() const;

  GpuProfileSnapshot GpuProfile() const { return profiler_.Snapshot(); }
  std::uint64_t ResourceCreations() const {
    return universal_.SurfaceCreations() + rtx_.ResourceCreations();
  }
  std::uint64_t StateCaptures() const { return universal_.StateCaptures(); }
  std::size_t RtxFailureCacheEntries() const {
    return rtx_.FailureCacheEntries();
  }
  unsigned CleanupPermutationMask() const {
    return universal_.LastCleanupPermutationMask();
  }

  static void MergeResults(EnhanceResult& total, const EnhanceResult& stage);

 private:
  enum class DetailChoice { None, Rtx, Fsr1, Cas };
  DetailChoice ChooseDetail(const Config& cfg, UINT inputWidth,
                            bool probableHdr, std::wstring& note) const;
  DetailChoice ChooseUniversal(const Config& cfg, UINT inputWidth,
                               bool probableHdr) const;
  bool GetDimensions(ID3D11ShaderResourceView* view, UINT& width,
                     UINT& height) const;

  FidelityFxBackend universal_;
  RtxVideoBackend rtx_;
  GpuProfiler profiler_;
};

}  // namespace hclr

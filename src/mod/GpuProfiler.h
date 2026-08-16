#pragma once
#include "Common.h"
#include <array>

namespace hclr {

enum class GpuStage : unsigned {
  Total = 0,
  Cleanup,
  Fsr1,
  Cas,
  RtxVsr,
  RtxHdr,
  Proof,
  DebugTint,
  Count,
};

struct GpuProfileSnapshot {
  std::uint64_t samples = 0;
  double totalMs = 0.0;
  double cleanupMs = 0.0;
  double fsrMs = 0.0;
  double casMs = 0.0;
  double rtxVsrMs = 0.0;
  double rtxHdrMs = 0.0;
  double proofMs = 0.0;
  double debugTintMs = 0.0;
};

class GpuProfiler {
 public:
  bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);
  void Shutdown();

  void BeginFrame();
  void BeginStage(GpuStage stage);
  void EndStage(GpuStage stage);
  void EndFrame();

  GpuProfileSnapshot Snapshot() const;

 private:
  static constexpr unsigned kRingSize = 4;
  static constexpr unsigned kSampleInterval = 30;
  static constexpr unsigned kStageCount =
      static_cast<unsigned>(GpuStage::Count);

  struct QuerySet {
    ComPtr<ID3D11Query> disjoint;
    std::array<ComPtr<ID3D11Query>, kStageCount> start;
    std::array<ComPtr<ID3D11Query>, kStageCount> end;
    std::array<bool, kStageCount> used{};
    bool pending = false;
  };

  void ResolveCompleted();
  void StoreStage(GpuStage stage, double ms);

  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  std::array<QuerySet, kRingSize> sets_;
  int activeSet_ = -1;
  std::uint64_t frameCounter_ = 0;
  mutable std::mutex snapshotMutex_;
  GpuProfileSnapshot snapshot_;
};

}  // namespace hclr

#include "GpuProfiler.h"

namespace hclr {

bool GpuProfiler::Initialize(ID3D11Device* device,
                             ID3D11DeviceContext* context) {
  Shutdown();
  if (!device || !context) return false;
  device_ = device;
  context_ = context;

  D3D11_QUERY_DESC disjointDesc{};
  disjointDesc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
  D3D11_QUERY_DESC timestampDesc{};
  timestampDesc.Query = D3D11_QUERY_TIMESTAMP;

  for (auto& set : sets_) {
    if (FAILED(device_->CreateQuery(&disjointDesc, &set.disjoint))) {
      Shutdown();
      return false;
    }
    for (unsigned stage = 0; stage < kStageCount; ++stage) {
      if (FAILED(device_->CreateQuery(&timestampDesc, &set.start[stage])) ||
          FAILED(device_->CreateQuery(&timestampDesc, &set.end[stage]))) {
        Shutdown();
        return false;
      }
    }
  }
  return true;
}

void GpuProfiler::Shutdown() {
  activeSet_ = -1;
  for (auto& set : sets_) {
    set = {};
  }
  context_.Reset();
  device_.Reset();
  std::lock_guard lock(snapshotMutex_);
  snapshot_ = {};
}

void GpuProfiler::StoreStage(GpuStage stage, double ms) {
  std::lock_guard lock(snapshotMutex_);
  switch (stage) {
    case GpuStage::Total: snapshot_.totalMs = ms; break;
    case GpuStage::Cleanup: snapshot_.cleanupMs = ms; break;
    case GpuStage::Fsr1: snapshot_.fsrMs = ms; break;
    case GpuStage::Cas: snapshot_.casMs = ms; break;
    case GpuStage::RtxVsr: snapshot_.rtxVsrMs = ms; break;
    case GpuStage::RtxHdr: snapshot_.rtxHdrMs = ms; break;
    case GpuStage::Proof: snapshot_.proofMs = ms; break;
    case GpuStage::DebugTint: snapshot_.debugTintMs = ms; break;
    case GpuStage::Count: break;
  }
}

void GpuProfiler::ResolveCompleted() {
  if (!context_) return;
  for (auto& set : sets_) {
    if (!set.pending) continue;

    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
    if (context_->GetData(set.disjoint.Get(), &disjoint, sizeof(disjoint),
                          D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
      continue;
    }
    if (disjoint.Disjoint || disjoint.Frequency == 0) {
      set.pending = false;
      set.used.fill(false);
      continue;
    }

    std::array<UINT64, kStageCount> start{};
    std::array<UINT64, kStageCount> end{};
    bool ready = true;
    for (unsigned stage = 0; stage < kStageCount; ++stage) {
      if (!set.used[stage]) continue;
      if (context_->GetData(set.start[stage].Get(), &start[stage],
                            sizeof(UINT64),
                            D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
          context_->GetData(set.end[stage].Get(), &end[stage],
                            sizeof(UINT64),
                            D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
        ready = false;
        break;
      }
    }
    if (!ready) continue;

    for (unsigned stage = 0; stage < kStageCount; ++stage) {
      if (!set.used[stage] || end[stage] < start[stage]) continue;
      const double ms = static_cast<double>(end[stage] - start[stage]) *
                        1000.0 / static_cast<double>(disjoint.Frequency);
      StoreStage(static_cast<GpuStage>(stage), ms);
    }
    {
      std::lock_guard lock(snapshotMutex_);
      ++snapshot_.samples;
    }
    set.pending = false;
    set.used.fill(false);
  }
}

void GpuProfiler::BeginFrame() {
  activeSet_ = -1;
  if (!context_ || !device_) return;
  ResolveCompleted();
  ++frameCounter_;
  if ((frameCounter_ % kSampleInterval) != 0) return;

  for (unsigned i = 0; i < kRingSize; ++i) {
    if (!sets_[i].pending) {
      activeSet_ = static_cast<int>(i);
      auto& set = sets_[i];
      set.used.fill(false);
      context_->Begin(set.disjoint.Get());
      return;
    }
  }
}

void GpuProfiler::BeginStage(GpuStage stage) {
  if (activeSet_ < 0 || !context_) return;
  const unsigned index = static_cast<unsigned>(stage);
  if (index >= kStageCount) return;
  auto& set = sets_[static_cast<unsigned>(activeSet_)];
  set.used[index] = true;
  context_->End(set.start[index].Get());
}

void GpuProfiler::EndStage(GpuStage stage) {
  if (activeSet_ < 0 || !context_) return;
  const unsigned index = static_cast<unsigned>(stage);
  if (index >= kStageCount) return;
  auto& set = sets_[static_cast<unsigned>(activeSet_)];
  if (!set.used[index]) return;
  context_->End(set.end[index].Get());
}

void GpuProfiler::EndFrame() {
  if (activeSet_ < 0 || !context_) return;
  auto& set = sets_[static_cast<unsigned>(activeSet_)];
  context_->End(set.disjoint.Get());
  set.pending = true;
  activeSet_ = -1;
}

GpuProfileSnapshot GpuProfiler::Snapshot() const {
  std::lock_guard lock(snapshotMutex_);
  return snapshot_;
}

}  // namespace hclr

#include "EnhancementPipeline.h"
#include "Log.h"

namespace hclr {

bool EnhancementPipeline::Initialize(
    ID3D11Device* device, ID3D11DeviceContext* context,
    const std::filesystem::path& shaderRoot) {
  const bool universal = universal_.Initialize(device, context, shaderRoot);
  const bool rtx = rtx_.Initialize(device, context);
  profiler_.Initialize(device, context);  // optional/non-fatal diagnostics
  if (!universal) {
    LogWarn(L"Universal enhancement backend unavailable: {}",
            universal_.LastError());
  }
  return universal || rtx;
}

bool EnhancementPipeline::GetDimensions(
    ID3D11ShaderResourceView* view, UINT& width, UINT& height) const {
  if (!view) return false;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return false;
  D3D11_TEXTURE2D_DESC desc{};
  texture->GetDesc(&desc);
  width = desc.Width;
  height = desc.Height;
  return width > 0 && height > 0;
}

EnhancementPipeline::DetailChoice EnhancementPipeline::ChooseUniversal(
    const Config& cfg, UINT inputWidth, bool probableHdr) const {
  const bool allowed = universal_.Available() &&
      !(probableHdr && cfg.bypassUniversalOnProbableHdr);
  if (!allowed) return DetailChoice::None;
  const unsigned safeAutoLimit = cfg.allowHighResAutoUpscale
      ? cfg.autoUpscaleMaxInputWidth
      : std::min(cfg.autoUpscaleMaxInputWidth, 4096u);
  if (inputWidth < safeAutoLimit && cfg.upscaleScale > 1.001f) {
    return DetailChoice::Fsr1;
  }
  return DetailChoice::Cas;
}

EnhancementPipeline::DetailChoice EnhancementPipeline::ChooseDetail(
    const Config& cfg, UINT inputWidth, bool probableHdr,
    std::wstring& note) const {
  if (cfg.enhancementMode == EnhancementMode::Off) {
    return DetailChoice::None;
  }

  const bool universalAllowed = universal_.Available() &&
      !(probableHdr && cfg.bypassUniversalOnProbableHdr);

  switch (cfg.enhancementMode) {
    case EnhancementMode::RtxVsr:
      if (cfg.rtxVsr && rtx_.VsrAvailable()) return DetailChoice::Rtx;
      note = L"RTX VSR requested but unavailable.";
      break;
    case EnhancementMode::Fsr1:
      if (universalAllowed) return DetailChoice::Fsr1;
      note = probableHdr
                 ? L"FSR 1 bypassed for probable HDR/10-bit input."
                 : L"FSR 1 shader backend unavailable.";
      break;
    case EnhancementMode::Cas:
      if (universalAllowed) return DetailChoice::Cas;
      note = probableHdr
                 ? L"CAS bypassed for probable HDR/10-bit input."
                 : L"CAS shader backend unavailable.";
      break;
    case EnhancementMode::Auto:
      if (cfg.rtxVsr && rtx_.VsrAvailable()) return DetailChoice::Rtx;
      if (const auto universal = ChooseUniversal(cfg, inputWidth, probableHdr);
          universal != DetailChoice::None) {
        return universal;
      }
      note = probableHdr
                 ? L"Universal detail recovery bypassed for probable HDR input."
                 : L"No detail-recovery backend is available.";
      return DetailChoice::None;
    case EnhancementMode::Off:
    default:
      return DetailChoice::None;
  }

  if (!cfg.fallbackOnUnavailable) return DetailChoice::None;
  const auto fallback = ChooseUniversal(cfg, inputWidth, probableHdr);
  if (fallback == DetailChoice::Fsr1) {
    note += L" Falling back to FSR 1.";
  } else if (fallback == DetailChoice::Cas) {
    note += L" Falling back to CAS.";
  }
  return fallback;
}

void EnhancementPipeline::MergeResults(
    EnhanceResult& total, const EnhanceResult& stage) {
  if (stage.view) {
    total.view = stage.view;
    if (!stage.backend.empty()) {
      if (!total.backend.empty()) total.backend += L" -> ";
      total.backend += stage.backend;
    }
  }
  total.cleanupApplied = total.cleanupApplied || stage.cleanupApplied;
  total.fsrApplied = total.fsrApplied || stage.fsrApplied;
  total.casApplied = total.casApplied || stage.casApplied;
  total.vsrApplied = total.vsrApplied || stage.vsrApplied;
  total.hdrApplied = total.hdrApplied || stage.hdrApplied;
  total.debugTintApplied = total.debugTintApplied || stage.debugTintApplied;
  total.proofApplied = total.proofApplied || stage.proofApplied;
  if (stage.outputWidth) total.outputWidth = stage.outputWidth;
  if (stage.outputHeight) total.outputHeight = stage.outputHeight;
  if (!stage.detail.empty()) {
    if (!total.detail.empty()) total.detail += L" ";
    total.detail += stage.detail;
  }
}

EnhanceResult EnhancementPipeline::EnhanceBase(
    ID3D11ShaderResourceView* input, const Config& cfg,
    bool probableHdr) {
  EnhanceResult total;
  if (!input || !cfg.enabled) return total;

  UINT inputWidth = 0, inputHeight = 0;
  if (!GetDimensions(input, inputWidth, inputHeight)) {
    total.detail = L"Media SRV is not a Texture2D.";
    return total;
  }
  total.outputWidth = inputWidth;
  total.outputHeight = inputHeight;

  profiler_.BeginFrame();
  profiler_.BeginStage(GpuStage::Total);
  bool universalBatch = false;
  auto ensureUniversalBatch = [&]() {
    if (!universalBatch) {
      universal_.BeginBatch();
      universalBatch = true;
    }
  };
  auto finish = [&]() {
    if (universalBatch) universal_.EndBatch();
    profiler_.EndStage(GpuStage::Total);
    profiler_.EndFrame();
  };

  std::wstring selectionNote;
  DetailChoice detail = ChooseDetail(cfg, inputWidth, probableHdr, selectionNote);
  ID3D11ShaderResourceView* current = input;
  ComPtr<ID3D11ShaderResourceView> currentHolder;
  bool cleanupAttempted = false;

  const bool universalAllowed = universal_.Available() &&
      !(probableHdr && cfg.bypassUniversalOnProbableHdr);
  auto applyCleanup = [&]() {
    if (cleanupAttempted || !cfg.cleanup || !universalAllowed) return;
    cleanupAttempted = true;
    ensureUniversalBatch();
    profiler_.BeginStage(GpuStage::Cleanup);
    auto cleanup = universal_.ApplyCleanup(current, cfg);
    profiler_.EndStage(GpuStage::Cleanup);
    MergeResults(total, cleanup);
    if (cleanup.view) {
      currentHolder = cleanup.view;
      current = currentHolder.Get();
    }
  };

  if (detail != DetailChoice::None &&
      (detail != DetailChoice::Rtx || cfg.cleanupBeforeRtx)) {
    applyCleanup();
  }

  auto runDetail = [&](DetailChoice choice) {
    switch (choice) {
      case DetailChoice::Rtx:
        profiler_.BeginStage(GpuStage::RtxVsr);
        {
          auto result = rtx_.ApplyVsr(current, cfg);
          profiler_.EndStage(GpuStage::RtxVsr);
          return result;
        }
      case DetailChoice::Fsr1:
        ensureUniversalBatch();
        profiler_.BeginStage(GpuStage::Fsr1);
        {
          auto result = universal_.ApplyFsr1(current, cfg);
          profiler_.EndStage(GpuStage::Fsr1);
          return result;
        }
      case DetailChoice::Cas:
        ensureUniversalBatch();
        profiler_.BeginStage(GpuStage::Cas);
        {
          auto result = universal_.ApplyCas(current, cfg);
          profiler_.EndStage(GpuStage::Cas);
          return result;
        }
      case DetailChoice::None:
      default:
        return EnhanceResult{};
    }
  };

  EnhanceResult detailResult = runDetail(detail);

  if (detail != DetailChoice::None && !detailResult.view &&
      cfg.fallbackOnUnavailable) {
    if (!detailResult.detail.empty()) {
      if (!selectionNote.empty()) selectionNote += L" ";
      selectionNote += detailResult.detail;
    }

    if (detail == DetailChoice::Rtx) {
      detail = ChooseUniversal(cfg, inputWidth, probableHdr);
      if (detail != DetailChoice::None) {
        selectionNote += detail == DetailChoice::Fsr1
                             ? L" Runtime fallback: FSR 1."
                             : L" Runtime fallback: CAS.";
        applyCleanup();
        detailResult = runDetail(detail);
      }
    } else if (detail == DetailChoice::Fsr1 && universalAllowed) {
      selectionNote += L" Runtime fallback: CAS.";
      detail = DetailChoice::Cas;
      detailResult = runDetail(detail);
    }
  }

  MergeResults(total, detailResult);
  if (detailResult.view) {
    currentHolder = detailResult.view;
    current = currentHolder.Get();
  }

  if (cfg.hdr) {
    profiler_.BeginStage(GpuStage::RtxHdr);
    auto hdr = rtx_.ApplyHdr(current, cfg, probableHdr);
    profiler_.EndStage(GpuStage::RtxHdr);
    MergeResults(total, hdr);
    if (hdr.view) {
      currentHolder = hdr.view;
      current = currentHolder.Get();
    }
  }

  if (!selectionNote.empty()) {
    if (!total.detail.empty()) total.detail += L" ";
    total.detail += selectionNote;
  }
  if (total.view) total.view = currentHolder;
  finish();
  return total;
}

EnhanceResult EnhancementPipeline::ApplyProof(
    ID3D11ShaderResourceView* original,
    ID3D11ShaderResourceView* processed,
    const Config& cfg) {
  EnhanceResult result;
  if (!original || cfg.proofMode == ProofMode::Off || !universal_.Available()) {
    return result;
  }
  ID3D11ShaderResourceView* proofInput = processed ? processed : original;
  const ULONGLONG period = std::max<ULONGLONG>(100, cfg.flickerMs);
  const float phase = static_cast<float>(GetTickCount64() % period) /
                      static_cast<float>(period);
  profiler_.BeginFrame();
  profiler_.BeginStage(GpuStage::Proof);
  universal_.BeginBatch();
  result = universal_.ApplyProof(original, proofInput, cfg, phase);
  universal_.EndBatch();
  profiler_.EndStage(GpuStage::Proof);
  profiler_.EndFrame();
  return result;
}

// Red Test is intentionally NOT applied in the generic enhancement path.
// It is routed only through DebugTintOnly on the confirmed video presentation
// texture so scene/UI candidates can never be tinted by ordinary enhancement.
EnhanceResult EnhancementPipeline::Enhance(
    ID3D11ShaderResourceView* input, const Config& cfg,
    bool probableHdr) {
  EnhanceResult total = EnhanceBase(input, cfg, probableHdr);
  if (cfg.proofMode != ProofMode::Off && universal_.Available()) {
    auto proof = ApplyProof(input, total.view ? total.view.Get() : input, cfg);
    if (proof.view && !total.view && !total.cleanupApplied &&
        !total.fsrApplied && !total.casApplied && !total.vsrApplied &&
        !total.hdrApplied) {
      proof.detail += proof.detail.empty() ? L"" : L" ";
      proof.detail += L"Proof is active; no enhancement backend changed this frame.";
    }
    MergeResults(total, proof);
  }
  return total;
}

EnhanceResult EnhancementPipeline::DebugTintOnly(
    ID3D11ShaderResourceView* input, float strength) {
  if (!universal_.Available()) return {};
  profiler_.BeginFrame();
  profiler_.BeginStage(GpuStage::DebugTint);
  universal_.BeginBatch();
  auto result = universal_.ApplyDebugRedTint(input, strength);
  universal_.EndBatch();
  profiler_.EndStage(GpuStage::DebugTint);
  profiler_.EndFrame();
  return result;
}

void EnhancementPipeline::Shutdown() {
  profiler_.Shutdown();
  rtx_.Shutdown();
  universal_.Shutdown();
}

std::wstring EnhancementPipeline::BackendSummary() const {
  std::wstring summary = universal_.Available()
                             ? L"Universal cleanup/FSR 1/CAS"
                             : L"Universal unavailable";
  if (rtx_.Available()) summary += L" + NVIDIA RTX Video";
  return summary;
}

}  // namespace hclr

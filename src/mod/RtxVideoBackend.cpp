#include "RtxVideoBackend.h"
#include "Log.h"
#include <algorithm>
#include <cmath>

#ifdef HCLR_WITH_NVIDIA_SDK
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_defs.h>
#include <nvsdk_ngx_defs_vsr.h>
#include <nvsdk_ngx_helpers_vsr.h>
#include <nvsdk_ngx_defs_truehdr.h>
#include <nvsdk_ngx_helpers_truehdr.h>
#endif

namespace hclr {
#ifdef HCLR_WITH_NVIDIA_SDK
struct RtxVideoBackend::NvidiaState {
  NVSDK_NGX_Parameter* vsrParams = nullptr;
  NVSDK_NGX_Parameter* hdrParams = nullptr;
  NVSDK_NGX_Handle* vsrFeature = nullptr;
  NVSDK_NGX_Handle* hdrFeature = nullptr;
};
#endif

// Keep both construction and destruction out-of-line. With a unique_ptr to an
// incomplete PIMPL type, MSVC may instantiate member cleanup from an inline
// defaulted constructor for exception-unwind paths, which requires the pointee
// to be complete. At this point NvidiaState is fully defined.
RtxVideoBackend::RtxVideoBackend() = default;

RtxVideoBackend::~RtxVideoBackend() {
  Shutdown();
}

bool RtxVideoBackend::Initialize(
    ID3D11Device* device, ID3D11DeviceContext* context) {
  Shutdown();
  device_ = device;
  context_ = context;
  vsrAvailable_ = false;
  hdrAvailable_ = false;
  vsrTextureCache_.reserve(4);
  hdrTextureCache_.reserve(4);
  failedVsrKeys_.reserve(32);
  failedHdrKeys_.reserve(32);
#ifdef HCLR_WITH_NVIDIA_SDK
  nv_ = std::make_unique<NvidiaState>();
  constexpr const char* kProjectId = "6d9e8a54-7b6d-4fb9-b9de-2fc2f4045f38";
  const auto status = NVSDK_NGX_D3D11_Init_with_ProjectID(
      kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, HCLR_VERSION, L".", device);
  if (NVSDK_NGX_FAILED(status)) {
    LogWarn(L"NGX D3D11 init failed: 0x{:08X}",
            static_cast<unsigned>(status));
    return false;
  }

  const auto vsrParams =
      NVSDK_NGX_D3D11_GetCapabilityParameters(&nv_->vsrParams);
  const auto hdrParams =
      NVSDK_NGX_D3D11_GetCapabilityParameters(&nv_->hdrParams);
  NVSDK_NGX_Feature_Create_Params create{};
  if (NVSDK_NGX_SUCCEED(vsrParams)) {
    const auto createVsr = NGX_D3D11_CREATE_VSR_EXT(
        context, &nv_->vsrFeature, nv_->vsrParams, &create);
    vsrAvailable_ = NVSDK_NGX_SUCCEED(createVsr) && nv_->vsrFeature;
    if (!vsrAvailable_) {
      LogWarn(L"RTX VSR feature creation failed: 0x{:08X}",
              static_cast<unsigned>(createVsr));
    }
  }
  if (NVSDK_NGX_SUCCEED(hdrParams)) {
    const auto createHdr = NGX_D3D11_CREATE_TRUEHDR_EXT(
        context, &nv_->hdrFeature, nv_->hdrParams, &create);
    hdrAvailable_ = NVSDK_NGX_SUCCEED(createHdr) && nv_->hdrFeature;
    if (!hdrAvailable_) {
      LogWarn(L"RTX Video HDR feature creation failed: 0x{:08X}",
              static_cast<unsigned>(createHdr));
    }
  }
  return Available();
#else
  LogWarn(L"Built without NVIDIA RTX Video SDK; universal FSR/CAS remains available.");
  return false;
#endif
}

bool RtxVideoBackend::GetDimensions(
    ID3D11ShaderResourceView* input, UINT& width, UINT& height,
    DXGI_FORMAT& format) const {
  if (!input) return false;
  ComPtr<ID3D11Resource> resource;
  input->GetResource(&resource);
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return false;
  D3D11_TEXTURE2D_DESC desc{};
  texture->GetDesc(&desc);
  width = desc.Width;
  height = desc.Height;
  format = desc.Format;
  return width > 0 && height > 0;
}

std::uint64_t RtxVideoBackend::VsrKey(
    UINT inputWidth, UINT inputHeight, DXGI_FORMAT inputFormat,
    UINT outputWidth, UINT outputHeight, int quality) const {
  std::uint64_t key = 1469598103934665603ull;
  const std::uint64_t values[] = {
      inputWidth, inputHeight, static_cast<unsigned>(inputFormat),
      outputWidth, outputHeight, static_cast<unsigned>(quality)};
  for (const auto value : values) {
    key ^= value;
    key *= 1099511628211ull;
  }
  return key;
}

std::uint64_t RtxVideoBackend::HdrKey(
    UINT width, UINT height, DXGI_FORMAT inputFormat,
    const Config& cfg) const {
  std::uint64_t key = 1469598103934665603ull;
  const std::uint64_t values[] = {
      width, height, static_cast<unsigned>(inputFormat),
      static_cast<unsigned>(cfg.hdrContrast * 1000.0f),
      static_cast<unsigned>(cfg.hdrSaturation * 1000.0f),
      static_cast<unsigned>(cfg.hdrMiddleGray * 1000.0f),
      static_cast<unsigned>(cfg.hdrPeakNits)};
  for (const auto value : values) {
    key ^= value;
    key *= 1099511628211ull;
  }
  return key;
}

RtxVideoBackend::TextureCacheEntry* RtxVideoBackend::AcquireTexture(
    UINT width, UINT height, DXGI_FORMAT format,
    std::vector<TextureCacheEntry>& cache) {
  ++cacheUseSerial_;
  for (auto& entry : cache) {
    if (entry.texture && entry.width == width && entry.height == height &&
        entry.format == format) {
      entry.lastUse = cacheUseSerial_;
      return &entry;
    }
  }

  TextureCacheEntry created;
  created.width = width;
  created.height = height;
  created.format = format;
  created.lastUse = cacheUseSerial_;
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = width;
  desc.Height = height;
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = format;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET |
                   D3D11_BIND_UNORDERED_ACCESS;
  HRESULT hr = device_->CreateTexture2D(&desc, nullptr, &created.texture);
  if (FAILED(hr)) {
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    hr = device_->CreateTexture2D(&desc, nullptr, &created.texture);
  }
  if (FAILED(hr) || FAILED(device_->CreateShaderResourceView(
                        created.texture.Get(), nullptr, &created.view))) {
    return nullptr;
  }
  ++resourceCreations_;

  constexpr std::size_t kCacheLimit = 4;
  if (cache.size() < kCacheLimit) {
    cache.push_back(std::move(created));
    return &cache.back();
  }
  auto lru = std::min_element(
      cache.begin(), cache.end(), [](const TextureCacheEntry& a,
                                     const TextureCacheEntry& b) {
        return a.lastUse < b.lastUse;
      });
  *lru = std::move(created);
  return &*lru;
}

EnhanceResult RtxVideoBackend::ApplyVsr(
    ID3D11ShaderResourceView* input, const Config& cfg) {
  EnhanceResult result;
  result.backend = L"NVIDIA RTX Video Super Resolution";
  if (!input || !cfg.enabled || !cfg.rtxVsr) return result;
#ifndef HCLR_WITH_NVIDIA_SDK
  result.detail = L"RTX Video SDK not present; Auto can use FSR 1/CAS.";
  return result;
#else
  if (!vsrAvailable_ || !nv_) {
    result.detail = L"RTX VSR unavailable on this system/build.";
    return result;
  }
  UINT inputWidth = 0, inputHeight = 0;
  DXGI_FORMAT inputFormat = DXGI_FORMAT_UNKNOWN;
  if (!GetDimensions(input, inputWidth, inputHeight, inputFormat)) {
    result.detail = L"Media resource is not Texture2D.";
    return result;
  }
  const float limitW = static_cast<float>(cfg.maxOutputWidth) /
                       static_cast<float>(inputWidth);
  const float limitH = static_cast<float>(cfg.maxOutputHeight) /
                       static_cast<float>(inputHeight);
  const float scale = std::max(
      1.0f, std::min({cfg.upscaleScale, limitW, limitH, 2.0f}));
  UINT outputWidth = std::max(
      inputWidth, static_cast<UINT>(std::lround(inputWidth * scale)));
  UINT outputHeight = std::max(
      inputHeight, static_cast<UINT>(std::lround(inputHeight * scale)));
  outputWidth = (outputWidth + 1u) & ~1u;
  outputHeight = (outputHeight + 1u) & ~1u;

  const std::uint64_t failureKey = VsrKey(
      inputWidth, inputHeight, inputFormat, outputWidth, outputHeight,
      cfg.vsrQuality);
  if (failedVsrKeys_.contains(failureKey)) {
    result.detail = L"RTX VSR failure cache hit for this exact input/output shape and quality; NGX evaluation skipped.";
    return result;
  }
  auto* output = AcquireTexture(
      outputWidth, outputHeight, inputFormat, vsrTextureCache_);
  if (!output) {
    result.detail = L"Failed creating RTX VSR output texture.";
    return result;
  }
  ComPtr<ID3D11Resource> inputResource;
  input->GetResource(&inputResource);
  NVSDK_NGX_D3D11_VSR_Eval_Params params{};
  params.pInput = inputResource.Get();
  params.pOutput = output->texture.Get();
  params.InputSubrectBase.X = 0;
  params.InputSubrectBase.Y = 0;
  params.InputSubrectSize.Width = inputWidth;
  params.InputSubrectSize.Height = inputHeight;
  params.OutputSubrectBase.X = 0;
  params.OutputSubrectBase.Y = 0;
  params.OutputSubrectSize.Width = outputWidth;
  params.OutputSubrectSize.Height = outputHeight;
  params.QualityLevel = cfg.vsrQuality <= 1
                            ? NVSDK_NGX_VSR_Quality_Low
                            : (cfg.vsrQuality == 2
                                   ? NVSDK_NGX_VSR_Quality_Medium
                                   : NVSDK_NGX_VSR_Quality_High);
  const auto evaluation = NGX_D3D11_EVALUATE_VSR_EXT(
      context_.Get(), nv_->vsrFeature, nv_->vsrParams, &params);
  if (NVSDK_NGX_FAILED(evaluation)) {
    failedVsrKeys_.insert(failureKey);
    result.detail = L"RTX VSR evaluation failed; this exact input/output shape and quality is cached as unsupported for the session.";
    return result;
  }
  result.view = output->view;
  result.vsrApplied = true;
  result.outputWidth = outputWidth;
  result.outputHeight = outputHeight;
  return result;
#endif
}

EnhanceResult RtxVideoBackend::ApplyHdr(
    ID3D11ShaderResourceView* input, const Config& cfg,
    bool probableHdr) {
  EnhanceResult result;
  result.backend = L"NVIDIA RTX Video HDR";
  if (!input || !cfg.hdr) return result;
#ifndef HCLR_WITH_NVIDIA_SDK
  result.detail = L"RTX Video HDR requires an SDK-enabled build.";
  return result;
#else
  if (!cfg.hdrExperimentalAcknowledged) {
    result.detail = L"RTX Video HDR requires the experimental acknowledgement.";
    return result;
  }
  if (cfg.autoBypassProbableHdr && probableHdr) {
    result.detail = L"RTX Video HDR bypassed: source appears HDR/10-bit.";
    return result;
  }
  if (!hdrAvailable_ || !nv_) {
    result.detail = L"RTX Video HDR unavailable on this system/build.";
    return result;
  }
  UINT width = 0, height = 0;
  DXGI_FORMAT inputFormat = DXGI_FORMAT_UNKNOWN;
  if (!GetDimensions(input, width, height, inputFormat)) {
    result.detail = L"HDR input is not Texture2D.";
    return result;
  }
  constexpr DXGI_FORMAT kHdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
  const std::uint64_t failureKey = HdrKey(width, height, inputFormat, cfg);
  if (failedHdrKeys_.contains(failureKey)) {
    result.detail = L"RTX HDR failure cache hit for this exact input/settings shape; NGX evaluation skipped.";
    return result;
  }
  auto* output = AcquireTexture(width, height, kHdrFormat, hdrTextureCache_);
  if (!output) {
    result.detail = L"Failed creating RTX HDR output texture.";
    return result;
  }
  ComPtr<ID3D11Resource> inputResource;
  input->GetResource(&inputResource);
  NVSDK_NGX_D3D11_TRUEHDR_Eval_Params params{};
  params.pInput = inputResource.Get();
  params.pOutput = output->texture.Get();
  params.InputSubrectTL.X = 0;
  params.InputSubrectTL.Y = 0;
  params.InputSubrectBR.Width = width;
  params.InputSubrectBR.Height = height;
  params.OutputSubrectTL.X = 0;
  params.OutputSubrectTL.Y = 0;
  params.OutputSubrectBR.Width = width;
  params.OutputSubrectBR.Height = height;
  params.Contrast = cfg.hdrContrast;
  params.Saturation = cfg.hdrSaturation;
  params.MiddleGray = cfg.hdrMiddleGray;
  params.MaxLuminance = cfg.hdrPeakNits;
  const auto evaluation = NGX_D3D11_EVALUATE_TRUEHDR_EXT(
      context_.Get(), nv_->hdrFeature, nv_->hdrParams, &params);
  if (NVSDK_NGX_FAILED(evaluation)) {
    failedHdrKeys_.insert(failureKey);
    result.detail = L"RTX Video HDR evaluation failed; this exact input/settings shape is cached for the session.";
    return result;
  }
  result.view = output->view;
  result.hdrApplied = true;
  result.outputWidth = width;
  result.outputHeight = height;
  return result;
#endif
}

void RtxVideoBackend::Shutdown() {
#ifdef HCLR_WITH_NVIDIA_SDK
  if (nv_) {
    if (nv_->vsrFeature) NVSDK_NGX_D3D11_ReleaseFeature(nv_->vsrFeature);
    if (nv_->hdrFeature) NVSDK_NGX_D3D11_ReleaseFeature(nv_->hdrFeature);
    if (nv_->vsrParams) NVSDK_NGX_D3D11_DestroyParameters(nv_->vsrParams);
    if (nv_->hdrParams) NVSDK_NGX_D3D11_DestroyParameters(nv_->hdrParams);
    nv_.reset();
    // RTX Video SDK 1.1 follows current NGX and exposes the device-scoped
    // Shutdown1 API by default; deprecated Shutdown() is only declared when
    // NGX_ENABLE_DEPRECATED_SHUTDOWN is enabled.
    NVSDK_NGX_D3D11_Shutdown1(device_.Get());
  }
#endif
  vsrAvailable_ = false;
  hdrAvailable_ = false;
  vsrTextureCache_.clear();
  hdrTextureCache_.clear();
  failedVsrKeys_.clear();
  failedHdrKeys_.clear();
  cacheUseSerial_ = 0;
  resourceCreations_ = 0;
  context_.Reset();
  device_.Reset();
}

std::wstring RtxVideoBackend::BackendName() const {
#ifdef HCLR_WITH_NVIDIA_SDK
  return Available() ? L"NVIDIA RTX Video SDK" : L"NVIDIA RTX unavailable";
#else
  return L"Universal-only build (NVIDIA SDK omitted)";
#endif
}

}  // namespace hclr

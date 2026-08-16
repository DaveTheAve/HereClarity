#pragma once
#include "Common.h"
#include "Config.h"
#include "EnhancementTypes.h"
#include <unordered_set>

namespace hclr {

class RtxVideoBackend {
 public:
  RtxVideoBackend();
  ~RtxVideoBackend();

  RtxVideoBackend(const RtxVideoBackend&) = delete;
  RtxVideoBackend& operator=(const RtxVideoBackend&) = delete;
  RtxVideoBackend(RtxVideoBackend&&) = delete;
  RtxVideoBackend& operator=(RtxVideoBackend&&) = delete;

  bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);
  EnhanceResult ApplyVsr(ID3D11ShaderResourceView* input, const Config& cfg);
  EnhanceResult ApplyHdr(ID3D11ShaderResourceView* input, const Config& cfg,
                         bool probableHdr);
  void Shutdown();

  bool Available() const { return vsrAvailable_ || hdrAvailable_; }
  bool VsrAvailable() const { return vsrAvailable_; }
  bool HdrAvailable() const { return hdrAvailable_; }
  std::wstring BackendName() const;
  std::uint64_t ResourceCreations() const { return resourceCreations_; }
  std::size_t FailureCacheEntries() const {
    return failedVsrKeys_.size() + failedHdrKeys_.size();
  }

 private:
  struct TextureCacheEntry {
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    std::uint64_t lastUse = 0;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
  };

  TextureCacheEntry* AcquireTexture(
      UINT width, UINT height, DXGI_FORMAT format,
      std::vector<TextureCacheEntry>& cache);
  bool GetDimensions(ID3D11ShaderResourceView* input, UINT& width,
                     UINT& height, DXGI_FORMAT& format) const;
  std::uint64_t VsrKey(UINT inputWidth, UINT inputHeight,
                       DXGI_FORMAT inputFormat, UINT outputWidth,
                       UINT outputHeight, int quality) const;
  std::uint64_t HdrKey(UINT width, UINT height, DXGI_FORMAT inputFormat,
                       const Config& cfg) const;

  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  bool vsrAvailable_ = false;
  bool hdrAvailable_ = false;
  std::vector<TextureCacheEntry> vsrTextureCache_;
  std::vector<TextureCacheEntry> hdrTextureCache_;
  std::unordered_set<std::uint64_t> failedVsrKeys_;
  std::unordered_set<std::uint64_t> failedHdrKeys_;
  std::uint64_t cacheUseSerial_ = 0;
  std::uint64_t resourceCreations_ = 0;
#ifdef HCLR_WITH_NVIDIA_SDK
  struct NvidiaState;
  std::unique_ptr<NvidiaState> nv_;
#endif
};

}  // namespace hclr

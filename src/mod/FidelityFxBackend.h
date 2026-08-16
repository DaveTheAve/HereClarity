#pragma once
#include "Common.h"
#include "Config.h"
#include "EnhancementTypes.h"
#include <array>

namespace hclr {

class FidelityFxBackend {
 public:
  bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                  const std::filesystem::path& shaderRoot);
  EnhanceResult ApplyCleanup(ID3D11ShaderResourceView* input,
                             const Config& cfg);
  EnhanceResult ApplyFsr1(ID3D11ShaderResourceView* input,
                          const Config& cfg);
  EnhanceResult ApplyCas(ID3D11ShaderResourceView* input,
                         const Config& cfg);
  EnhanceResult ApplyDebugRedTint(ID3D11ShaderResourceView* input,
                                  float strength = 0.45f);
  EnhanceResult ApplyProof(ID3D11ShaderResourceView* original,
                           ID3D11ShaderResourceView* processed,
                           const Config& cfg, float flickerPhase);

  // Multiple universal passes in one video frame share a single compute-state
  // snapshot. Individual dispatches still unbind their SRV/UAV hazards, but the
  // expensive CSGet*/restore sequence happens once per enhancement evaluation.
  void BeginBatch();
  void EndBatch();
  void Shutdown();

  bool Available() const { return available_; }
  const std::wstring& LastError() const { return lastError_; }
  std::uint64_t SurfaceCreations() const { return surfaceCreations_; }
  std::uint64_t StateCaptures() const { return stateCaptures_; }
  unsigned LastCleanupPermutationMask() const {
    return lastCleanupPermutationMask_;
  }

 private:
  struct Surface {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    std::uint64_t lastUse = 0;
  };
  using SurfaceCache = std::vector<Surface>;

  struct ComputeStateSnapshot {
    ComPtr<ID3D11ComputeShader> shader;
    std::array<ComPtr<ID3D11ClassInstance>, 256> classes;
    UINT classCount = 0;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> srvs;
    ComPtr<ID3D11UnorderedAccessView> uav;
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11SamplerState> sampler;
    bool valid = false;
  };

  Surface* AcquireSurface(UINT width, UINT height, SurfaceCache& cache);
  bool CreateConstantBuffer(UINT byteWidth, ComPtr<ID3D11Buffer>& buffer);
  bool GetDimensions(ID3D11ShaderResourceView* view, UINT& width,
                     UINT& height) const;
  bool Dispatch(ID3D11ComputeShader* shader,
                ID3D11ShaderResourceView* input,
                ID3D11UnorderedAccessView* output,
                ID3D11Buffer* constants,
                UINT groupsX, UINT groupsY,
                ID3D11ShaderResourceView* secondInput = nullptr);
  bool Upload(ID3D11Buffer* buffer, const void* data, std::size_t bytes);
  bool CaptureComputeState(ComputeStateSnapshot& state);
  void RestoreComputeState(ComputeStateSnapshot& state);
  void UnbindInternalViews();
  unsigned CleanupPermutationMask(const Config& cfg) const;

  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  ComPtr<ID3D11SamplerState> sampler_;
  std::array<ComPtr<ID3D11ComputeShader>, 17> cleanupShaders_;
  ComPtr<ID3D11ComputeShader> easuShader_;
  ComPtr<ID3D11ComputeShader> rcasShader_;
  ComPtr<ID3D11ComputeShader> casShader_;
  ComPtr<ID3D11ComputeShader> debugTintShader_;
  ComPtr<ID3D11ComputeShader> proofShader_;
  ComPtr<ID3D11Buffer> cleanupConstants_;
  ComPtr<ID3D11Buffer> fsrConstants_;
  ComPtr<ID3D11Buffer> casConstants_;
  ComPtr<ID3D11Buffer> debugTintConstants_;
  ComPtr<ID3D11Buffer> proofConstants_;

  SurfaceCache cleanupSurfaces_;
  SurfaceCache easuSurfaces_;
  SurfaceCache rcasSurfaces_;
  SurfaceCache casSurfaces_;
  SurfaceCache debugTintSurfaces_;
  SurfaceCache proofSurfaces_;

  ComputeStateSnapshot batchState_;
  unsigned batchDepth_ = 0;
  bool available_ = false;
  std::wstring lastError_;
  std::uint64_t surfaceUseSerial_ = 0;
  std::uint64_t surfaceCreations_ = 0;
  std::uint64_t stateCaptures_ = 0;
  unsigned lastCleanupPermutationMask_ = 0;
};

}  // namespace hclr

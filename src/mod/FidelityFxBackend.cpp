#include "FidelityFxBackend.h"
#include "Log.h"
#include "ShaderCompiler.h"
#include <cmath>
#include <cstdint>

#define A_CPU 1
#include <ffx_a.h>
#include <ffx_fsr1.h>
#include <ffx_cas.h>

namespace hclr {
namespace {
constexpr DXGI_FORMAT kWorkingFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr std::size_t kSurfaceCacheLimit = 4;

UINT AlignConstantBuffer(UINT bytes) {
  return (bytes + 15u) & ~15u;
}

UINT EvenDimension(float value, UINT minimum) {
  const UINT rounded = std::max(minimum, static_cast<UINT>(std::lround(value)));
  return (rounded + 1u) & ~1u;
}
}  // namespace

bool FidelityFxBackend::Initialize(
    ID3D11Device* device, ID3D11DeviceContext* context,
    const std::filesystem::path& shaderRoot) {
  Shutdown();
  device_ = device;
  context_ = context;
  lastError_.clear();

  cleanupSurfaces_.reserve(kSurfaceCacheLimit);
  easuSurfaces_.reserve(kSurfaceCacheLimit);
  rcasSurfaces_.reserve(kSurfaceCacheLimit);
  casSurfaces_.reserve(kSurfaceCacheLimit);
  debugTintSurfaces_.reserve(kSurfaceCacheLimit);
  proofSurfaces_.reserve(kSurfaceCacheLimit);

  if (!device_ || !context_) {
    lastError_ = L"D3D11 device/context unavailable.";
    return false;
  }

  // Compile all 15 non-empty cleanup feature masks once. Runtime sliders choose
  // a permutation by enabled operation, letting D3DCompile remove disabled
  // branches entirely instead of evaluating them for every 5K/6K/8K pixel.
  // Index 16 is a separate wide-tile diagnostic permutation used only when all
  // four cleanup controls are deliberately set to 100%. Normal presets keep the
  // cheaper radius-1 / 10x10 shared tile even though all four features are on.
  for (unsigned mask = 1; mask < 16; ++mask) {
    const char* denoise = (mask & 0x1u) ? "1" : "0";
    const char* deband = (mask & 0x2u) ? "1" : "0";
    const char* deblock = (mask & 0x4u) ? "1" : "0";
    const char* dering = (mask & 0x8u) ? "1" : "0";
    D3D_SHADER_MACRO macros[] = {
        {"HCLR_ENABLE_DENOISE", denoise},
        {"HCLR_ENABLE_DEBAND", deband},
        {"HCLR_ENABLE_DEBLOCK", deblock},
        {"HCLR_ENABLE_DERING", dering},
        {"HCLR_EXTREME_CAPABLE", "0"},
        {nullptr, nullptr},
    };
    std::wstring error;
    if (!CompileComputeShader(device_.Get(), shaderRoot / L"Cleanup.hlsl",
                              cleanupShaders_[mask], error, macros)) {
      lastError_ = L"Cleanup.hlsl permutation " + std::to_wstring(mask) +
                   L": " + error;
      LogWarn(L"Universal cleanup shader compile failed: {}", lastError_);
      return false;
    }
  }
  {
    D3D_SHADER_MACRO extremeMacros[] = {
        {"HCLR_ENABLE_DENOISE", "1"},
        {"HCLR_ENABLE_DEBAND", "1"},
        {"HCLR_ENABLE_DEBLOCK", "1"},
        {"HCLR_ENABLE_DERING", "1"},
        {"HCLR_EXTREME_CAPABLE", "1"},
        {nullptr, nullptr},
    };
    std::wstring error;
    if (!CompileComputeShader(device_.Get(), shaderRoot / L"Cleanup.hlsl",
                              cleanupShaders_[16], error, extremeMacros)) {
      lastError_ = L"Cleanup.hlsl extreme diagnostic permutation: " + error;
      LogWarn(L"Universal cleanup shader compile failed: {}", lastError_);
      return false;
    }
  }

  const std::pair<const wchar_t*, ComPtr<ID3D11ComputeShader>*> shaders[] = {
      {L"FsrEasu.hlsl", &easuShader_},
      {L"FsrRcas.hlsl", &rcasShader_},
      {L"Cas.hlsl", &casShader_},
      {L"DebugTint.hlsl", &debugTintShader_},
      {L"Proof.hlsl", &proofShader_},
  };
  for (const auto& [name, target] : shaders) {
    std::wstring error;
    if (!CompileComputeShader(device_.Get(), shaderRoot / name, *target, error)) {
      lastError_ = std::wstring(name) + L": " + error;
      LogWarn(L"Universal enhancement shader compile failed: {}", lastError_);
      return false;
    }
  }

  D3D11_SAMPLER_DESC sampler{};
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
  sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
  sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sampler.MaxLOD = D3D11_FLOAT32_MAX;
  if (FAILED(device_->CreateSamplerState(&sampler, &sampler_))) {
    lastError_ = L"CreateSamplerState failed.";
    return false;
  }

  if (!CreateConstantBuffer(32, cleanupConstants_) ||
      !CreateConstantBuffer(80, fsrConstants_) ||
      !CreateConstantBuffer(64, casConstants_) ||
      !CreateConstantBuffer(16, debugTintConstants_) ||
      !CreateConstantBuffer(48, proofConstants_)) {
    lastError_ = L"Unable to create universal enhancement constant buffers.";
    return false;
  }

  available_ = true;
  LogInfo(L"Universal FidelityFX/CAS backend initialized with tiled cleanup "
          L"and 15 feature permutations + 1 extreme diagnostic permutation");
  return true;
}

bool FidelityFxBackend::CreateConstantBuffer(
    UINT byteWidth, ComPtr<ID3D11Buffer>& buffer) {
  D3D11_BUFFER_DESC desc{};
  desc.ByteWidth = AlignConstantBuffer(byteWidth);
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  return SUCCEEDED(device_->CreateBuffer(&desc, nullptr, &buffer));
}

FidelityFxBackend::Surface* FidelityFxBackend::AcquireSurface(
    UINT width, UINT height, SurfaceCache& cache) {
  ++surfaceUseSerial_;
  for (auto& surface : cache) {
    if (surface.texture && surface.width == width && surface.height == height &&
        surface.format == kWorkingFormat) {
      surface.lastUse = surfaceUseSerial_;
      return &surface;
    }
  }

  Surface created;
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = width;
  desc.Height = height;
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = kWorkingFormat;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
  if (FAILED(device_->CreateTexture2D(&desc, nullptr, &created.texture)) ||
      FAILED(device_->CreateShaderResourceView(
          created.texture.Get(), nullptr, &created.srv)) ||
      FAILED(device_->CreateUnorderedAccessView(
          created.texture.Get(), nullptr, &created.uav))) {
    return nullptr;
  }
  created.width = width;
  created.height = height;
  created.format = kWorkingFormat;
  created.lastUse = surfaceUseSerial_;
  ++surfaceCreations_;

  if (cache.size() < kSurfaceCacheLimit) {
    cache.push_back(std::move(created));
    return &cache.back();
  }
  auto lru = std::min_element(
      cache.begin(), cache.end(), [](const Surface& a, const Surface& b) {
        return a.lastUse < b.lastUse;
      });
  *lru = std::move(created);
  return &*lru;
}

bool FidelityFxBackend::GetDimensions(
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

bool FidelityFxBackend::Upload(
    ID3D11Buffer* buffer, const void* data, std::size_t bytes) {
  if (!buffer || !data || bytes == 0) return false;
  D3D11_BUFFER_DESC desc{};
  buffer->GetDesc(&desc);
  if (bytes > desc.ByteWidth) return false;
  context_->UpdateSubresource(buffer, 0, nullptr, data, 0, 0);
  return true;
}

bool FidelityFxBackend::CaptureComputeState(ComputeStateSnapshot& state) {
  if (!context_) return false;
  state = {};
  ID3D11ComputeShader* shaderRaw = nullptr;
  ID3D11ClassInstance* classRaw[256]{};
  UINT classCount = static_cast<UINT>(std::size(classRaw));
  ID3D11ShaderResourceView* srvRaw[2]{};
  ID3D11UnorderedAccessView* uavRaw = nullptr;
  ID3D11Buffer* bufferRaw = nullptr;
  ID3D11SamplerState* samplerRaw = nullptr;
  context_->CSGetShader(&shaderRaw, classRaw, &classCount);
  context_->CSGetShaderResources(0, 2, srvRaw);
  context_->CSGetUnorderedAccessViews(0, 1, &uavRaw);
  context_->CSGetConstantBuffers(0, 1, &bufferRaw);
  context_->CSGetSamplers(0, 1, &samplerRaw);

  state.shader.Attach(shaderRaw);
  state.classCount = std::min<UINT>(classCount,
      static_cast<UINT>(state.classes.size()));
  for (UINT index = 0; index < state.classCount; ++index) {
    state.classes[index].Attach(classRaw[index]);
  }
  state.srvs[0].Attach(srvRaw[0]);
  state.srvs[1].Attach(srvRaw[1]);
  state.uav.Attach(uavRaw);
  state.buffer.Attach(bufferRaw);
  state.sampler.Attach(samplerRaw);
  state.valid = true;
  ++stateCaptures_;
  return true;
}

void FidelityFxBackend::UnbindInternalViews() {
  if (!context_) return;
  ID3D11ShaderResourceView* nullSrvs[2]{};
  ID3D11UnorderedAccessView* nullUav = nullptr;
  context_->CSSetShaderResources(0, 2, nullSrvs);
  context_->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
}

void FidelityFxBackend::RestoreComputeState(ComputeStateSnapshot& state) {
  if (!context_ || !state.valid) return;
  ID3D11ClassInstance* classPtrs[256]{};
  for (UINT index = 0; index < state.classCount; ++index) {
    classPtrs[index] = state.classes[index].Get();
  }
  ID3D11ShaderResourceView* srvs[2] = {
      state.srvs[0].Get(), state.srvs[1].Get()};
  ID3D11UnorderedAccessView* uav = state.uav.Get();
  ID3D11Buffer* buffer = state.buffer.Get();
  ID3D11SamplerState* sampler = state.sampler.Get();
  context_->CSSetShader(state.shader.Get(),
                        state.classCount ? classPtrs : nullptr,
                        state.classCount);
  context_->CSSetShaderResources(0, 2, srvs);
  context_->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
  context_->CSSetConstantBuffers(0, 1, &buffer);
  context_->CSSetSamplers(0, 1, &sampler);
  state = {};
}

void FidelityFxBackend::BeginBatch() {
  if (++batchDepth_ != 1) return;
  if (!CaptureComputeState(batchState_)) batchDepth_ = 0;
}

void FidelityFxBackend::EndBatch() {
  if (batchDepth_ == 0) return;
  if (--batchDepth_ != 0) return;
  UnbindInternalViews();
  RestoreComputeState(batchState_);
}

bool FidelityFxBackend::Dispatch(
    ID3D11ComputeShader* shader, ID3D11ShaderResourceView* input,
    ID3D11UnorderedAccessView* output, ID3D11Buffer* constants,
    UINT groupsX, UINT groupsY,
    ID3D11ShaderResourceView* secondInput) {
  if (!shader || !input || !output || !constants || !context_) return false;

  ComputeStateSnapshot localState;
  const bool ownState = batchDepth_ == 0;
  if (ownState && !CaptureComputeState(localState)) return false;

  ID3D11ShaderResourceView* srvs[] = {input, secondInput};
  ID3D11UnorderedAccessView* uavs[] = {output};
  ID3D11Buffer* buffers[] = {constants};
  ID3D11SamplerState* samplers[] = {sampler_.Get()};
  context_->CSSetShader(shader, nullptr, 0);
  context_->CSSetShaderResources(0, secondInput ? 2u : 1u, srvs);
  context_->CSSetUnorderedAccessViews(0, 1, uavs, nullptr);
  context_->CSSetConstantBuffers(0, 1, buffers);
  context_->CSSetSamplers(0, 1, samplers);
  context_->Dispatch(groupsX, groupsY, 1);

  // Always remove our hazards between passes. In a batch, the application's
  // original compute state is restored once after the final pass.
  UnbindInternalViews();
  if (ownState) RestoreComputeState(localState);
  return true;
}

unsigned FidelityFxBackend::CleanupPermutationMask(const Config& cfg) const {
  unsigned mask = 0;
  if (cfg.denoiseStrength > 0.0001f) mask |= 0x1u;
  if (cfg.debandStrength > 0.0001f) mask |= 0x2u;
  if (cfg.deblockStrength > 0.0001f) mask |= 0x4u;
  if (cfg.deringStrength > 0.0001f) mask |= 0x8u;
  return mask;
}

EnhanceResult FidelityFxBackend::ApplyCleanup(
    ID3D11ShaderResourceView* input, const Config& cfg) {
  EnhanceResult result;
  result.backend = L"Universal cleanup";
  const unsigned mask = CleanupPermutationMask(cfg);
  lastCleanupPermutationMask_ = mask;
  if (!available_ || !input || mask == 0) return result;

  UINT width = 0, height = 0;
  if (!GetDimensions(input, width, height)) {
    result.detail = L"Cleanup input is not a Texture2D.";
    return result;
  }
  Surface* surface = AcquireSurface(width, height, cleanupSurfaces_);
  if (!surface) {
    result.detail = L"Unable to allocate cleanup surface.";
    return result;
  }

  struct Constants {
    float invSize[2];
    float denoise;
    float deband;
    float deblock;
    float dering;
    std::uint32_t outputSize[2];
  };
  static_assert(sizeof(Constants) == 32,
                "Cleanup constant buffer must match HLSL packing");
  Constants constants{};
  constants.invSize[0] = 1.0f / static_cast<float>(width);
  constants.invSize[1] = 1.0f / static_cast<float>(height);
  constants.denoise = cfg.denoiseStrength;
  constants.deband = cfg.debandStrength;
  constants.deblock = cfg.deblockStrength;
  constants.dering = cfg.deringStrength;
  constants.outputSize[0] = width;
  constants.outputSize[1] = height;
  if (!Upload(cleanupConstants_.Get(), &constants, sizeof(constants))) {
    result.detail = L"Cleanup constant upload failed.";
    return result;
  }
  const bool extreme = mask == 0xFu &&
      std::min(std::min(cfg.denoiseStrength, cfg.debandStrength),
               std::min(cfg.deblockStrength, cfg.deringStrength)) > 0.995f;
  const unsigned shaderIndex = extreme ? 16u : mask;
  if (!Dispatch(cleanupShaders_[shaderIndex].Get(), input, surface->uav.Get(),
                cleanupConstants_.Get(), (width + 7u) / 8u,
                (height + 7u) / 8u)) {
    result.detail = L"Cleanup dispatch failed.";
    return result;
  }
  result.view = surface->srv;
  result.cleanupApplied = true;
  result.outputWidth = width;
  result.outputHeight = height;
  return result;
}

EnhanceResult FidelityFxBackend::ApplyFsr1(
    ID3D11ShaderResourceView* input, const Config& cfg) {
  EnhanceResult result;
  result.backend = L"AMD FidelityFX FSR 1";
  if (!available_ || !input) return result;

  UINT inputWidth = 0, inputHeight = 0;
  if (!GetDimensions(input, inputWidth, inputHeight)) {
    result.detail = L"FSR input is not a Texture2D.";
    return result;
  }
  const float limitW = static_cast<float>(cfg.maxOutputWidth) /
                       static_cast<float>(inputWidth);
  const float limitH = static_cast<float>(cfg.maxOutputHeight) /
                       static_cast<float>(inputHeight);
  const float scale = std::max(
      1.0f, std::min({cfg.upscaleScale, limitW, limitH, 2.0f}));
  const UINT outputWidth = EvenDimension(inputWidth * scale, inputWidth);
  const UINT outputHeight = EvenDimension(inputHeight * scale, inputHeight);
  if (outputWidth == inputWidth && outputHeight == inputHeight) {
    return ApplyCas(input, cfg);
  }
  Surface* easu = AcquireSurface(outputWidth, outputHeight, easuSurfaces_);
  Surface* rcas = AcquireSurface(outputWidth, outputHeight, rcasSurfaces_);
  if (!easu || !rcas) {
    result.detail = L"Unable to allocate FSR surfaces.";
    return result;
  }

  std::uint32_t constants[20]{};
  FsrEasuCon(constants + 0, constants + 4, constants + 8, constants + 12,
             static_cast<float>(inputWidth), static_cast<float>(inputHeight),
             static_cast<float>(inputWidth), static_cast<float>(inputHeight),
             static_cast<float>(outputWidth), static_cast<float>(outputHeight));
  constants[16] = outputWidth;
  constants[17] = outputHeight;
  if (!Upload(fsrConstants_.Get(), constants, sizeof(constants))) {
    result.detail = L"FSR EASU constant upload failed.";
    return result;
  }
  if (!Dispatch(easuShader_.Get(), input, easu->uav.Get(),
                fsrConstants_.Get(), (outputWidth + 15u) / 16u,
                (outputHeight + 15u) / 16u)) {
    result.detail = L"FSR EASU dispatch failed.";
    return result;
  }

  std::fill(std::begin(constants), std::end(constants), 0u);
  const float sharpnessStops = 2.0f * (1.0f - cfg.rcasStrength);
  FsrRcasCon(constants, sharpnessStops);
  constants[16] = outputWidth;
  constants[17] = outputHeight;
  if (!Upload(fsrConstants_.Get(), constants, sizeof(constants))) {
    result.detail = L"FSR RCAS constant upload failed.";
    return result;
  }
  if (!Dispatch(rcasShader_.Get(), easu->srv.Get(), rcas->uav.Get(),
                fsrConstants_.Get(), (outputWidth + 15u) / 16u,
                (outputHeight + 15u) / 16u)) {
    result.detail = L"FSR RCAS dispatch failed.";
    return result;
  }

  result.view = rcas->srv;
  result.fsrApplied = true;
  result.outputWidth = outputWidth;
  result.outputHeight = outputHeight;
  return result;
}

EnhanceResult FidelityFxBackend::ApplyCas(
    ID3D11ShaderResourceView* input, const Config& cfg) {
  EnhanceResult result;
  result.backend = L"AMD FidelityFX CAS";
  if (!available_ || !input || cfg.casStrength <= 0.0001f) return result;
  UINT width = 0, height = 0;
  if (!GetDimensions(input, width, height)) {
    result.detail = L"CAS input is not a Texture2D.";
    return result;
  }
  Surface* surface = AcquireSurface(width, height, casSurfaces_);
  if (!surface) {
    result.detail = L"Unable to allocate CAS surface.";
    return result;
  }

  std::uint32_t constants[16]{};
  CasSetup(constants + 0, constants + 4, cfg.casStrength,
           static_cast<float>(width), static_cast<float>(height),
           static_cast<float>(width), static_cast<float>(height));
  constants[8] = width;
  constants[9] = height;
  if (!Upload(casConstants_.Get(), constants, sizeof(constants))) {
    result.detail = L"CAS constant upload failed.";
    return result;
  }
  if (!Dispatch(casShader_.Get(), input, surface->uav.Get(),
                casConstants_.Get(), (width + 15u) / 16u,
                (height + 15u) / 16u)) {
    result.detail = L"CAS dispatch failed.";
    return result;
  }
  result.view = surface->srv;
  result.casApplied = true;
  result.outputWidth = width;
  result.outputHeight = height;
  return result;
}

EnhanceResult FidelityFxBackend::ApplyDebugRedTint(
    ID3D11ShaderResourceView* input, float strength) {
  EnhanceResult result;
  result.backend = L"DEBUG RED TINT";
  if (!available_ || !input) return result;

  UINT width = 0, height = 0;
  if (!GetDimensions(input, width, height)) {
    result.detail = L"Debug-tint input is not a Texture2D.";
    return result;
  }
  Surface* surface = AcquireSurface(width, height, debugTintSurfaces_);
  if (!surface) {
    result.detail = L"Unable to allocate debug-tint surface.";
    return result;
  }
  struct Constants {
    std::uint32_t outputSize[2];
    float strength;
    float padding;
  } constants{{width, height}, std::clamp(strength, 0.05f, 0.90f), 0.0f};
  if (!Upload(debugTintConstants_.Get(), &constants, sizeof(constants))) {
    result.detail = L"Debug-tint constant upload failed.";
    return result;
  }
  if (!Dispatch(debugTintShader_.Get(), input, surface->uav.Get(),
                debugTintConstants_.Get(), (width + 7u) / 8u,
                (height + 7u) / 8u)) {
    result.detail = L"Debug-tint dispatch failed.";
    return result;
  }
  result.view = surface->srv;
  result.debugTintApplied = true;
  result.outputWidth = width;
  result.outputHeight = height;
  return result;
}

EnhanceResult FidelityFxBackend::ApplyProof(
    ID3D11ShaderResourceView* original,
    ID3D11ShaderResourceView* processed,
    const Config& cfg, float flickerPhase) {
  EnhanceResult result;
  if (!available_ || !original || !processed ||
      cfg.proofMode == ProofMode::Off) {
    return result;
  }

  UINT originalWidth = 0, originalHeight = 0;
  UINT outputWidth = 0, outputHeight = 0;
  if (!GetDimensions(original, originalWidth, originalHeight) ||
      !GetDimensions(processed, outputWidth, outputHeight)) {
    result.detail = L"Visual-proof input is not Texture2D.";
    return result;
  }
  Surface* surface = AcquireSurface(outputWidth, outputHeight, proofSurfaces_);
  if (!surface) {
    result.detail = L"Unable to allocate visual-proof surface.";
    return result;
  }

  struct Constants {
    float originalInvSize[2];
    float processedInvSize[2];
    std::uint32_t outputSize[2];
    std::uint32_t mode;
    float splitPosition;
    float differenceGain;
    float flickerPhase;
    float padding[2];
  };
  static_assert(sizeof(Constants) == 48,
                "Proof constant buffer must match HLSL packing");
  Constants constants{};
  constants.originalInvSize[0] = 1.0f / static_cast<float>(originalWidth);
  constants.originalInvSize[1] = 1.0f / static_cast<float>(originalHeight);
  constants.processedInvSize[0] = 1.0f / static_cast<float>(outputWidth);
  constants.processedInvSize[1] = 1.0f / static_cast<float>(outputHeight);
  constants.outputSize[0] = outputWidth;
  constants.outputSize[1] = outputHeight;
  constants.mode = cfg.proofMode == ProofMode::Split ? 1u
                   : cfg.proofMode == ProofMode::Difference ? 2u
                   : 3u;
  constants.splitPosition = cfg.proofSplit;
  constants.differenceGain = cfg.differenceGain;
  constants.flickerPhase = flickerPhase;
  if (!Upload(proofConstants_.Get(), &constants, sizeof(constants))) {
    result.detail = L"Visual-proof constant upload failed.";
    return result;
  }
  if (!Dispatch(proofShader_.Get(), original, surface->uav.Get(),
                proofConstants_.Get(), (outputWidth + 7u) / 8u,
                (outputHeight + 7u) / 8u, processed)) {
    result.detail = L"Visual-proof dispatch failed.";
    return result;
  }

  result.view = surface->srv;
  result.proofApplied = true;
  result.outputWidth = outputWidth;
  result.outputHeight = outputHeight;
  result.backend = ProofModeName(cfg.proofMode);
  return result;
}

void FidelityFxBackend::Shutdown() {
  while (batchDepth_ > 0) EndBatch();
  cleanupSurfaces_.clear();
  easuSurfaces_.clear();
  rcasSurfaces_.clear();
  casSurfaces_.clear();
  debugTintSurfaces_.clear();
  proofSurfaces_.clear();
  for (auto& shader : cleanupShaders_) shader.Reset();
  easuShader_.Reset();
  rcasShader_.Reset();
  casShader_.Reset();
  debugTintShader_.Reset();
  proofShader_.Reset();
  cleanupConstants_.Reset();
  fsrConstants_.Reset();
  casConstants_.Reset();
  debugTintConstants_.Reset();
  proofConstants_.Reset();
  sampler_.Reset();
  context_.Reset();
  device_.Reset();
  batchState_ = {};
  available_ = false;
  surfaceUseSerial_ = 0;
  surfaceCreations_ = 0;
  stateCaptures_ = 0;
  lastCleanupPermutationMask_ = 0;
}

}  // namespace hclr

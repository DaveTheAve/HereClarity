#pragma once
#include "Common.h"
#include <d3d11.h>
#include <d3dcompiler.h>

namespace hclr {

bool CompileComputeShader(ID3D11Device* device,
                          const std::filesystem::path& path,
                          ComPtr<ID3D11ComputeShader>& shader,
                          std::wstring& error,
                          const D3D_SHADER_MACRO* defines = nullptr);

}  // namespace hclr

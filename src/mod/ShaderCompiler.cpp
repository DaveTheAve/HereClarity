#include "ShaderCompiler.h"
#include <d3dcompiler.h>

namespace hclr {
namespace {
std::wstring Utf8ToWide(const char* data, std::size_t size) {
  if (!data || size == 0) return {};
  const int count = MultiByteToWideChar(CP_UTF8, 0, data,
                                        static_cast<int>(size), nullptr, 0);
  if (count <= 0) {
    return L"Shader compiler returned an unreadable error message.";
  }
  std::wstring out(static_cast<std::size_t>(count), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(size), out.data(), count);
  return out;
}
}  // namespace

bool CompileComputeShader(ID3D11Device* device,
                          const std::filesystem::path& path,
                          ComPtr<ID3D11ComputeShader>& shader,
                          std::wstring& error,
                          const D3D_SHADER_MACRO* defines) {
  if (!device) {
    error = L"D3D11 device is unavailable.";
    return false;
  }
  UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifndef NDEBUG
  flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
  flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
  ComPtr<ID3DBlob> bytecode;
  ComPtr<ID3DBlob> messages;
  const HRESULT hr = D3DCompileFromFile(
      path.c_str(), defines, D3D_COMPILE_STANDARD_FILE_INCLUDE,
      "mainCS", "cs_5_0", flags, 0, &bytecode, &messages);
  if (FAILED(hr)) {
    if (messages) {
      error = Utf8ToWide(static_cast<const char*>(messages->GetBufferPointer()),
                         messages->GetBufferSize());
    } else {
      error = L"D3DCompileFromFile failed for " + path.wstring();
    }
    return false;
  }
  const HRESULT create = device->CreateComputeShader(
      bytecode->GetBufferPointer(), bytecode->GetBufferSize(), nullptr, &shader);
  if (FAILED(create)) {
    error = L"CreateComputeShader failed for " + path.wstring();
    return false;
  }
  return true;
}

}  // namespace hclr

#pragma once
#include "Common.h"

namespace hclr {

extern thread_local bool g_inMediaRender;
extern thread_local bool g_inMediaConversion;
extern thread_local bool g_internalD3D;

enum class MediaConversionKind : unsigned {
  ConvertMedia = 0,
  AlternateConvert = 1,
  ExternalConvert = 2,
  ConvertCore = 3,
};

struct D3D11HookDiagnostics {
  std::uint64_t mediaRenderCalls = 0;
  std::uint64_t convertMediaCalls = 0;
  std::uint64_t alternateConvertCalls = 0;
  std::uint64_t externalConvertCalls = 0;
  std::uint64_t convertCoreCalls = 0;
  std::uint64_t videoProcessorBltCalls = 0;
  std::uint64_t psSrvBindCalls = 0;
  std::uint64_t vsSrvBindCalls = 0;
  std::uint64_t gsSrvBindCalls = 0;
  std::uint64_t hsSrvBindCalls = 0;
  std::uint64_t dsSrvBindCalls = 0;
  std::uint64_t csSrvBindCalls = 0;
  std::uint64_t targetContextSrvBinds = 0;
  std::uint64_t otherContextSrvBinds = 0;
  std::uint64_t executeCommandListCalls = 0;
  std::uint64_t srvBindsInMediaRender = 0;
  std::uint64_t srvBindsInConversion = 0;
  std::uint64_t d3dWritesInMediaRender = 0;
  std::uint64_t d3dWritesInConversion = 0;
};

void BeginMediaRenderScope();
void EndMediaRenderScope();
void BeginMediaConversionScope(MediaConversionKind kind);
void EndMediaConversionScope();
D3D11HookDiagnostics GetD3D11HookDiagnostics();

bool InstallD3D11ContextHooks(ID3D11DeviceContext* context);

}  // namespace hclr

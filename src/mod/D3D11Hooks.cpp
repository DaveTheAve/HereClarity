#include "D3D11Hooks.h"

#include "Log.h"
#include "MediaTextureTracker.h"

#include <MinHook.h>
#include <array>

namespace hclr {
thread_local bool g_inMediaRender = false;
thread_local bool g_inMediaConversion = false;
thread_local bool g_internalD3D = false;

namespace {
thread_local unsigned g_mediaRenderThreadDepth = 0;
thread_local unsigned g_mediaConversionThreadDepth = 0;

struct PendingConversionOutput {
  ComPtr<ID3D11Resource> resource;
  ID3D11DeviceContext* context = nullptr;
  bool safeForEarlyProcessing = false;
};
thread_local std::vector<PendingConversionOutput> g_conversionOutputs;

void TrackConversionOutput(ID3D11DeviceContext* context,
                           ID3D11Resource* resource,
                           bool safeForEarlyProcessing) {
  if (!g_inMediaConversion || g_internalD3D || !resource) return;
  for (auto& item : g_conversionOutputs) {
    if (item.resource.Get() == resource) {
      if (context) item.context = context;
      item.safeForEarlyProcessing =
          item.safeForEarlyProcessing || safeForEarlyProcessing;
      return;
    }
  }
  PendingConversionOutput item;
  item.resource = resource;
  item.context = context;
  item.safeForEarlyProcessing = safeForEarlyProcessing;
  g_conversionOutputs.push_back(std::move(item));
}

std::atomic<std::uint64_t> g_mediaRenderCalls{0};
std::atomic<std::uint64_t> g_convertMediaCalls{0};
std::atomic<std::uint64_t> g_alternateConvertCalls{0};
std::atomic<std::uint64_t> g_externalConvertCalls{0};
std::atomic<std::uint64_t> g_convertCoreCalls{0};
std::atomic<std::uint64_t> g_videoProcessorBltCalls{0};
std::atomic<std::uint64_t> g_psSrvBindCalls{0};
std::atomic<std::uint64_t> g_vsSrvBindCalls{0};
std::atomic<std::uint64_t> g_gsSrvBindCalls{0};
std::atomic<std::uint64_t> g_hsSrvBindCalls{0};
std::atomic<std::uint64_t> g_dsSrvBindCalls{0};
std::atomic<std::uint64_t> g_csSrvBindCalls{0};
std::atomic<std::uint64_t> g_targetContextSrvBinds{0};
std::atomic<std::uint64_t> g_otherContextSrvBinds{0};
std::atomic<std::uint64_t> g_executeCommandListCalls{0};
std::atomic<std::uint64_t> g_srvBindsInMediaRender{0};
std::atomic<std::uint64_t> g_srvBindsInConversion{0};
std::atomic<std::uint64_t> g_d3dWritesInMediaRender{0};
std::atomic<std::uint64_t> g_d3dWritesInConversion{0};

using SetShaderResourcesFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, UINT, UINT, ID3D11ShaderResourceView* const*);
using PSSetShaderResourcesFn = SetShaderResourcesFn;
using VSSetShaderResourcesFn = SetShaderResourcesFn;
using GSSetShaderResourcesFn = SetShaderResourcesFn;
using HSSetShaderResourcesFn = SetShaderResourcesFn;
using DSSetShaderResourcesFn = SetShaderResourcesFn;
using CSSetShaderResourcesFn = SetShaderResourcesFn;
using CSSetUnorderedAccessViewsFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, UINT, UINT, ID3D11UnorderedAccessView* const*,
    const UINT*);
using OMSetRenderTargetsFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*,
    ID3D11DepthStencilView*);
using OMSetRenderTargetsAndUavsFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*,
    ID3D11DepthStencilView*, UINT, UINT,
    ID3D11UnorderedAccessView* const*, const UINT*);
using MapFn = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT,
    D3D11_MAPPED_SUBRESOURCE*);
using UnmapFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT);
using CopySubresourceRegionFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT, UINT, UINT, UINT,
    ID3D11Resource*, UINT, const D3D11_BOX*);
using CopyResourceFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, ID3D11Resource*);
using UpdateSubresourceFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT, const D3D11_BOX*,
    const void*, UINT, UINT);
using ResolveSubresourceFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11Resource*, UINT, ID3D11Resource*, UINT,
    DXGI_FORMAT);
using ExecuteCommandListFn = void(STDMETHODCALLTYPE*)(
    ID3D11DeviceContext*, ID3D11CommandList*, BOOL);
using CreateDeferredContextFn = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11Device*, UINT, ID3D11DeviceContext**);
using VideoProcessorBltFn = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11VideoContext*, ID3D11VideoProcessor*,
    ID3D11VideoProcessorOutputView*, UINT, UINT,
    const D3D11_VIDEO_PROCESSOR_STREAM*);

PSSetShaderResourcesFn g_originalPSSetShaderResources = nullptr;
VSSetShaderResourcesFn g_originalVSSetShaderResources = nullptr;
GSSetShaderResourcesFn g_originalGSSetShaderResources = nullptr;
HSSetShaderResourcesFn g_originalHSSetShaderResources = nullptr;
DSSetShaderResourcesFn g_originalDSSetShaderResources = nullptr;
CSSetShaderResourcesFn g_originalCSSetShaderResources = nullptr;

// Deferred contexts can use different D3D11 runtime entry points from the
// immediate context. Keep separate originals so we can hook both safely.
PSSetShaderResourcesFn g_deferredPSSetShaderResources = nullptr;
VSSetShaderResourcesFn g_deferredVSSetShaderResources = nullptr;
GSSetShaderResourcesFn g_deferredGSSetShaderResources = nullptr;
HSSetShaderResourcesFn g_deferredHSSetShaderResources = nullptr;
DSSetShaderResourcesFn g_deferredDSSetShaderResources = nullptr;
CSSetShaderResourcesFn g_deferredCSSetShaderResources = nullptr;

CSSetUnorderedAccessViewsFn g_originalCSSetUnorderedAccessViews = nullptr;
OMSetRenderTargetsFn g_originalOMSetRenderTargets = nullptr;
OMSetRenderTargetsAndUavsFn g_originalOMSetRenderTargetsAndUavs = nullptr;
MapFn g_originalMap = nullptr;
UnmapFn g_originalUnmap = nullptr;
CopySubresourceRegionFn g_originalCopySubresourceRegion = nullptr;
CopyResourceFn g_originalCopyResource = nullptr;
UpdateSubresourceFn g_originalUpdateSubresource = nullptr;
ResolveSubresourceFn g_originalResolveSubresource = nullptr;
ExecuteCommandListFn g_originalExecuteCommandList = nullptr;
VideoProcessorBltFn g_originalVideoProcessorBlt = nullptr;
CreateDeferredContextFn g_originalCreateDeferredContext = nullptr;
ID3D11DeviceContext* g_targetContext = nullptr;
void* g_immediateSrvTargets[6]{};
ComPtr<ID3D11VideoContext> g_targetVideoContext;

class InternalD3DScope {
 public:
  InternalD3DScope() { g_internalD3D = true; }
  ~InternalD3DScope() { g_internalD3D = false; }
  InternalD3DScope(const InternalD3DScope&) = delete;
  InternalD3DScope& operator=(const InternalD3DScope&) = delete;
};

CandidateStrength CurrentInputStrength() {
  return g_inMediaConversion ? CandidateStrength::StrongSource
                             : CandidateStrength::Weak;
}

CandidateStrength CurrentOutputStrength() {
  return g_inMediaConversion ? CandidateStrength::StrongOutput
                             : CandidateStrength::Weak;
}

bool InMediaScope() {
  return g_inMediaRender || g_inMediaConversion;
}

void NoteMediaWrite() {
  if (g_inMediaRender) {
    g_d3dWritesInMediaRender.fetch_add(1, std::memory_order_relaxed);
  }
  if (g_inMediaConversion) {
    g_d3dWritesInConversion.fetch_add(1, std::memory_order_relaxed);
  }
}

void MarkResource(ID3D11DeviceContext* context, ID3D11Resource* resource,
                  bool safeForEarlyProcessing = false) {
  if (!resource || g_internalD3D || !InMediaScope()) return;
  Tracker().Mark(resource, CurrentOutputStrength());
  TrackConversionOutput(context, resource, safeForEarlyProcessing);
  NoteMediaWrite();
}

void MarkShaderResources(UINT count, ID3D11ShaderResourceView* const* views) {
  if (!views || !InMediaScope() || g_internalD3D) return;
  if (g_inMediaRender) {
    g_srvBindsInMediaRender.fetch_add(1, std::memory_order_relaxed);
  }
  if (g_inMediaConversion) {
    g_srvBindsInConversion.fetch_add(1, std::memory_order_relaxed);
  }
  for (UINT index = 0; index < count; ++index) {
    if (!views[index]) continue;
    ComPtr<ID3D11Resource> resource;
    views[index]->GetResource(&resource);
    if (resource) Tracker().Mark(resource.Get(), CurrentInputStrength());
  }
}

void MarkRenderTargets(ID3D11DeviceContext* context, UINT count,
                       ID3D11RenderTargetView* const* views) {
  if (!views || !InMediaScope() || g_internalD3D) return;
  for (UINT index = 0; index < count; ++index) {
    if (!views[index]) continue;
    ComPtr<ID3D11Resource> resource;
    views[index]->GetResource(&resource);
    if (resource) {
      Tracker().Mark(resource.Get(), CurrentOutputStrength());
      TrackConversionOutput(context, resource.Get(), false);
      NoteMediaWrite();
    }
  }
}

void MarkUavs(ID3D11DeviceContext* context, UINT count,
              ID3D11UnorderedAccessView* const* views) {
  if (!views || !InMediaScope() || g_internalD3D) return;
  for (UINT index = 0; index < count; ++index) {
    if (!views[index]) continue;
    ComPtr<ID3D11Resource> resource;
    views[index]->GetResource(&resource);
    if (resource) {
      Tracker().Mark(resource.Get(), CurrentOutputStrength());
      TrackConversionOutput(context, resource.Get(), false);
      NoteMediaWrite();
    }
  }
}

void PropagateOrMark(ID3D11DeviceContext* context,
                     ID3D11Resource* destination,
                     ID3D11Resource* source,
                     bool safeForEarlyProcessing = false) {
  if (!destination || g_internalD3D) return;
  if (g_inMediaConversion) {
    Tracker().Mark(destination, CandidateStrength::StrongOutput);
    TrackConversionOutput(context, destination, safeForEarlyProcessing);
    NoteMediaWrite();
    return;
  }
  if (source && Tracker().IsTracked(source)) {
    Tracker().Propagate(destination, source);
    return;
  }
  if (g_inMediaRender) {
    Tracker().Mark(destination, CandidateStrength::Weak);
    NoteMediaWrite();
  }
}

void HandleShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views, SetShaderResourcesFn original,
    const wchar_t* stageName, std::atomic<std::uint64_t>& stageCounter,
    bool allowNormalEnhancement) {
  const auto bindNumber = stageCounter.fetch_add(1, std::memory_order_relaxed) + 1;
  if (stageName && bindNumber == 1) {
    LogInfo(L"D3D11 {}SetShaderResources hook observed its first bind", stageName);
  }

  const bool targetContext = context == g_targetContext;
  if (targetContext) {
    g_targetContextSrvBinds.fetch_add(1, std::memory_order_relaxed);
  } else {
    const auto other = g_otherContextSrvBinds.fetch_add(1, std::memory_order_relaxed) + 1;
    if (other <= 4 && context) {
      const auto type = context->GetType();
      LogInfo(L"shader-resource bind observed on additional D3D11 context: "
              L"stage={} context=0x{:X} type={}",
              stageName ? stageName : L"?",
              reinterpret_cast<std::uintptr_t>(context),
              type == D3D11_DEVICE_CONTEXT_DEFERRED ? L"DEFERRED" : L"IMMEDIATE");
    }
  }

  if (InMediaScope() && !g_internalD3D) {
    MarkShaderResources(count, views);
  }

  if (g_internalD3D || !views || count == 0) {
    original(context, startSlot, count, views);
    return;
  }

  const bool normalEnhancementPath =
      allowNormalEnhancement && !InMediaScope();

  // Even when this shader stage is not eligible for replacement, keep watching
  // for planar decoded-video SRVs (NV12/P010/P016). The final RGB presentation
  // texture is normally sampled by PS, but its YUV source may have been bound
  // earlier on CS or another stage.
  if (!g_internalD3D) {
    for (UINT index = 0; index < count; ++index) {
      Tracker().ObserveVideoSource(views[index]);
    }
  }

  if (!normalEnhancementPath && !Tracker().DebugRedActive()) {
    original(context, startSlot, count, views);
    return;
  }

  // D3D11 common-shader SRV binds are capped at 128 slots. Avoid allocating
  // two std::vectors on every PS bind (which can happen millions of times per
  // session); one fixed pointer array and one replacement ComPtr are enough
  // because HereClarity intentionally substitutes at most one primary media
  // candidate per bind call.
  if (count > D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT) {
    original(context, startSlot, count, views);
    return;
  }
  std::array<ID3D11ShaderResourceView*,
             D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> replacements{};
  std::copy_n(views, count, replacements.begin());
  ComPtr<ID3D11ShaderResourceView> hold;
  {
    InternalD3DScope scope;
    bool handledMediaCandidate = false;
    for (UINT index = 0; index < count; ++index) {
      if (handledMediaCandidate) continue;
      hold.Reset();
      bool matchedCandidate = false;
      replacements[index] = Tracker().Transform(
          views[index], hold, &matchedCandidate,
          normalEnhancementPath, stageName, targetContext, context);
      handledMediaCandidate = matchedCandidate;
    }
    // The selected replacement SRV remains alive through the original bind.
    original(context, startSlot, count, replacements.data());
  }
}

void STDMETHODCALLTYPE HookPSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_originalPSSetShaderResources, L"PS",
                        g_psSrvBindCalls, true);
}

void STDMETHODCALLTYPE HookVSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_originalVSSetShaderResources, L"VS",
                        g_vsSrvBindCalls, false);
}

void STDMETHODCALLTYPE HookGSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_originalGSSetShaderResources, L"GS",
                        g_gsSrvBindCalls, false);
}

void STDMETHODCALLTYPE HookHSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_originalHSSetShaderResources, L"HS",
                        g_hsSrvBindCalls, false);
}

void STDMETHODCALLTYPE HookDSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_originalDSSetShaderResources, L"DS",
                        g_dsSrvBindCalls, false);
}

void STDMETHODCALLTYPE HookCSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_originalCSSetShaderResources, L"CS",
                        g_csSrvBindCalls, false);
}

void STDMETHODCALLTYPE HookDeferredPSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_deferredPSSetShaderResources, L"PS(deferred)",
                        g_psSrvBindCalls, true);
}
void STDMETHODCALLTYPE HookDeferredVSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_deferredVSSetShaderResources, L"VS(deferred)",
                        g_vsSrvBindCalls, false);
}
void STDMETHODCALLTYPE HookDeferredGSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_deferredGSSetShaderResources, L"GS(deferred)",
                        g_gsSrvBindCalls, false);
}
void STDMETHODCALLTYPE HookDeferredHSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_deferredHSSetShaderResources, L"HS(deferred)",
                        g_hsSrvBindCalls, false);
}
void STDMETHODCALLTYPE HookDeferredDSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_deferredDSSetShaderResources, L"DS(deferred)",
                        g_dsSrvBindCalls, false);
}
void STDMETHODCALLTYPE HookDeferredCSSetShaderResources(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11ShaderResourceView* const* views) {
  HandleShaderResources(context, startSlot, count, views,
                        g_deferredCSSetShaderResources, L"CS(deferred)",
                        g_csSrvBindCalls, false);
}

void STDMETHODCALLTYPE HookCSSetUnorderedAccessViews(
    ID3D11DeviceContext* context, UINT startSlot, UINT count,
    ID3D11UnorderedAccessView* const* views, const UINT* initialCounts) {
  if (InMediaScope() && !g_internalD3D) MarkUavs(context, count, views);
  g_originalCSSetUnorderedAccessViews(
      context, startSlot, count, views, initialCounts);
}

void STDMETHODCALLTYPE HookOMSetRenderTargets(
    ID3D11DeviceContext* context, UINT count,
    ID3D11RenderTargetView* const* views,
    ID3D11DepthStencilView* depthStencil) {
  if (InMediaScope() && !g_internalD3D) MarkRenderTargets(context, count, views);
  g_originalOMSetRenderTargets(context, count, views, depthStencil);
}

void STDMETHODCALLTYPE HookOMSetRenderTargetsAndUavs(
    ID3D11DeviceContext* context, UINT numRtvs,
    ID3D11RenderTargetView* const* rtvs,
    ID3D11DepthStencilView* depthStencil, UINT uavStartSlot, UINT numUavs,
    ID3D11UnorderedAccessView* const* uavs, const UINT* initialCounts) {
  if (InMediaScope() && !g_internalD3D) {
    MarkRenderTargets(context, numRtvs, rtvs);
    MarkUavs(context, numUavs, uavs);
  }
  g_originalOMSetRenderTargetsAndUavs(
      context, numRtvs, rtvs, depthStencil, uavStartSlot, numUavs, uavs,
      initialCounts);
}

HRESULT STDMETHODCALLTYPE HookMap(
    ID3D11DeviceContext* context, ID3D11Resource* resource,
    UINT subresource, D3D11_MAP mapType, UINT mapFlags,
    D3D11_MAPPED_SUBRESOURCE* mapped) {
  return g_originalMap(
      context, resource, subresource, mapType, mapFlags, mapped);
}

void STDMETHODCALLTYPE HookUnmap(
    ID3D11DeviceContext* context, ID3D11Resource* resource,
    UINT subresource) {
  g_originalUnmap(context, resource, subresource);
  if (InMediaScope() && !g_internalD3D) {
    MarkResource(context, resource, true);
  }
  if (!g_internalD3D && !g_inMediaConversion && Tracker().IsStrong(resource)) {
    InternalD3DScope scope;
    Tracker().CommitConvertedFrame(resource, context, true);
  }
}

void STDMETHODCALLTYPE HookCopySubresourceRegion(
    ID3D11DeviceContext* context, ID3D11Resource* destination,
    UINT destinationSubresource, UINT destinationX, UINT destinationY,
    UINT destinationZ, ID3D11Resource* source, UINT sourceSubresource,
    const D3D11_BOX* sourceBox) {
  if (!g_internalD3D && (InMediaScope() || Tracker().IsTracked(source))) {
    PropagateOrMark(context, destination, source, false);
  }
  g_originalCopySubresourceRegion(
      context, destination, destinationSubresource, destinationX, destinationY,
      destinationZ, source, sourceSubresource, sourceBox);
  if (g_inMediaConversion && !g_internalD3D) {
    TrackConversionOutput(context, destination, true);
  } else if (!g_internalD3D && Tracker().IsStrong(destination)) {
    InternalD3DScope scope;
    Tracker().CommitConvertedFrame(destination, context, true);
  }
}

void STDMETHODCALLTYPE HookCopyResource(
    ID3D11DeviceContext* context, ID3D11Resource* destination,
    ID3D11Resource* source) {
  if (!g_internalD3D && (InMediaScope() || Tracker().IsTracked(source))) {
    PropagateOrMark(context, destination, source, false);
  }
  g_originalCopyResource(context, destination, source);
  if (g_inMediaConversion && !g_internalD3D) {
    TrackConversionOutput(context, destination, true);
  } else if (!g_internalD3D && Tracker().IsStrong(destination)) {
    InternalD3DScope scope;
    Tracker().CommitConvertedFrame(destination, context, true);
  }
}

void STDMETHODCALLTYPE HookUpdateSubresource(
    ID3D11DeviceContext* context, ID3D11Resource* destination,
    UINT destinationSubresource, const D3D11_BOX* destinationBox,
    const void* sourceData, UINT sourceRowPitch, UINT sourceDepthPitch) {
  g_originalUpdateSubresource(
      context, destination, destinationSubresource, destinationBox,
      sourceData, sourceRowPitch, sourceDepthPitch);
  if (InMediaScope() && !g_internalD3D) {
    MarkResource(context, destination, true);
  }
  if (!g_internalD3D && !g_inMediaConversion && Tracker().IsStrong(destination)) {
    InternalD3DScope scope;
    Tracker().CommitConvertedFrame(destination, context, true);
  }
}

void STDMETHODCALLTYPE HookResolveSubresource(
    ID3D11DeviceContext* context, ID3D11Resource* destination,
    UINT destinationSubresource, ID3D11Resource* source,
    UINT sourceSubresource, DXGI_FORMAT format) {
  if (!g_internalD3D && (InMediaScope() || Tracker().IsTracked(source))) {
    PropagateOrMark(context, destination, source, false);
  }
  g_originalResolveSubresource(
      context, destination, destinationSubresource, source, sourceSubresource,
      format);
  if (g_inMediaConversion && !g_internalD3D) {
    TrackConversionOutput(context, destination, true);
  } else if (!g_internalD3D && Tracker().IsStrong(destination)) {
    InternalD3DScope scope;
    Tracker().CommitConvertedFrame(destination, context, true);
  }
}

bool HookAndEnableDeferredMethod(void* target, void* immediateTarget,
                                 void* detour, void** original,
                                 const wchar_t* name) {
  if (!target) return false;
  if (target == immediateTarget) return true;  // immediate hook covers it.
  const MH_STATUS create = MH_CreateHook(target, detour, original);
  if (create != MH_OK && create != MH_ERROR_ALREADY_CREATED) {
    LogWarn(L"MinHook create deferred {} failed ({})", name,
            static_cast<int>(create));
    return false;
  }
  const MH_STATUS enable = MH_EnableHook(target);
  if (enable != MH_OK && enable != MH_ERROR_ENABLED) {
    LogWarn(L"MinHook enable deferred {} failed ({})", name,
            static_cast<int>(enable));
    return false;
  }
  return true;
}

bool InstallDeferredSrvHooks(ID3D11DeviceContext* context) {
  if (!context) return false;
  auto** vtable = *reinterpret_cast<void***>(context);
  struct D { std::size_t index; void* detour; void** original; const wchar_t* name; unsigned slot; };
  const D hooks[] = {
      {8, reinterpret_cast<void*>(HookDeferredPSSetShaderResources),
       reinterpret_cast<void**>(&g_deferredPSSetShaderResources), L"PSSetShaderResources", 0},
      {67, reinterpret_cast<void*>(HookDeferredCSSetShaderResources),
       reinterpret_cast<void**>(&g_deferredCSSetShaderResources), L"CSSetShaderResources", 5},
  };
  bool ok = true;
  for (const auto& hook : hooks) {
    ok = HookAndEnableDeferredMethod(vtable[hook.index], g_immediateSrvTargets[hook.slot],
                                     hook.detour, hook.original, hook.name) && ok;
  }
  LogInfo(L"D3D11 deferred context observed at 0x{:X}; shader-resource hooks {}",
          reinterpret_cast<std::uintptr_t>(context), ok ? L"ready" : L"partial");
  return ok;
}

HRESULT STDMETHODCALLTYPE HookCreateDeferredContext(
    ID3D11Device* device, UINT flags, ID3D11DeviceContext** deferredContext) {
  const HRESULT hr = g_originalCreateDeferredContext(device, flags, deferredContext);
  if (SUCCEEDED(hr) && deferredContext && *deferredContext) {
    InstallDeferredSrvHooks(*deferredContext);
  }
  return hr;
}

void STDMETHODCALLTYPE HookExecuteCommandList(
    ID3D11DeviceContext* context, ID3D11CommandList* commandList,
    BOOL restoreContextState) {
  const auto call = g_executeCommandListCalls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (call == 1) {
    LogInfo(L"D3D11 ExecuteCommandList observed; deferred-context rendering is active");
  }
  g_originalExecuteCommandList(context, commandList, restoreContextState);
}

HRESULT STDMETHODCALLTYPE HookVideoProcessorBlt(
    ID3D11VideoContext* videoContext, ID3D11VideoProcessor* processor,
    ID3D11VideoProcessorOutputView* outputView, UINT outputFrame,
    UINT streamCount, const D3D11_VIDEO_PROCESSOR_STREAM* streams) {
  const HRESULT result = g_originalVideoProcessorBlt(
      videoContext, processor, outputView, outputFrame, streamCount, streams);
  if (videoContext != g_targetVideoContext.Get() || g_internalD3D ||
      FAILED(result)) {
    return result;
  }

  const auto call =
      g_videoProcessorBltCalls.fetch_add(1, std::memory_order_relaxed) + 1;

  ComPtr<ID3D11Resource> outputResource;
  if (outputView) outputView->GetResource(&outputResource);
  if (outputResource) {
    Tracker().Mark(outputResource.Get(), CandidateStrength::StrongOutput);
    if (g_inMediaConversion) {
      // Fold VideoProcessorBlt into the outer conversion transaction so one
      // decoded frame advances the output generation once even when the private
      // conversion function also touches the same resource.
      TrackConversionOutput(g_targetContext, outputResource.Get(), true);
    } else {
      InternalD3DScope scope;
      Tracker().CommitConvertedFrame(outputResource.Get(), g_targetContext, true);
    }
  }

  if (streams) {
    for (UINT i = 0; i < streamCount; ++i) {
      if (!streams[i].Enable) continue;
      if (streams[i].pInputSurface) {
        ComPtr<ID3D11Resource> inputResource;
        streams[i].pInputSurface->GetResource(&inputResource);
        if (inputResource) {
          Tracker().Mark(inputResource.Get(), CandidateStrength::StrongSource);
        }
      }
      if (streams[i].pInputSurfaceRight) {
        ComPtr<ID3D11Resource> inputResourceRight;
        streams[i].pInputSurfaceRight->GetResource(&inputResourceRight);
        if (inputResourceRight) {
          Tracker().Mark(inputResourceRight.Get(),
                         CandidateStrength::StrongSource);
        }
      }
    }
  }

  if (call == 1) {
    D3D11_TEXTURE2D_DESC desc{};
    ComPtr<ID3D11Texture2D> texture;
    if (outputResource && SUCCEEDED(outputResource.As(&texture))) {
      texture->GetDesc(&desc);
      LogInfo(L"D3D11 VideoProcessorBlt observed: output {}x{} format={} "
              L"array={} streams={}",
              desc.Width, desc.Height, static_cast<unsigned>(desc.Format),
              desc.ArraySize, streamCount);
    } else {
      LogInfo(L"D3D11 VideoProcessorBlt observed (output resource unavailable)");
    }
  }
  return result;
}

bool HookMethod(void* target, void* detour, void** original,
                const wchar_t* name) {
  const MH_STATUS result = MH_CreateHook(target, detour, original);
  if (result != MH_OK && result != MH_ERROR_ALREADY_CREATED) {
    LogWarn(L"MinHook create {} failed ({})", name,
            static_cast<int>(result));
    return false;
  }
  return true;
}

bool InstallVideoContextHook(ID3D11DeviceContext* context) {
  g_targetVideoContext.Reset();
  if (!context || FAILED(context->QueryInterface(
                      IID_PPV_ARGS(&g_targetVideoContext))) ||
      !g_targetVideoContext) {
    LogInfo(L"ID3D11VideoContext is unavailable; VideoProcessorBlt tracing disabled");
    return true;  // Optional path; ordinary shader conversion may still work.
  }

  // ID3D11VideoContext inherits IUnknown (3) + ID3D11DeviceChild (4).
  // Counting methods in d3d11.h places VideoProcessorBlt at vtable index 53.
  constexpr std::size_t kVideoProcessorBltIndex = 53;
  auto** vtable = *reinterpret_cast<void***>(g_targetVideoContext.Get());
  if (!HookMethod(vtable[kVideoProcessorBltIndex],
                  reinterpret_cast<void*>(HookVideoProcessorBlt),
                  reinterpret_cast<void**>(&g_originalVideoProcessorBlt),
                  L"ID3D11VideoContext::VideoProcessorBlt")) {
    return false;
  }
  LogInfo(L"D3D11 VideoProcessorBlt hook installed");
  return true;
}
}  // namespace

void BeginMediaRenderScope() {
  ++g_mediaRenderThreadDepth;
  g_inMediaRender = true;
  const auto call =
      g_mediaRenderCalls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (call == 1) {
    LogInfo(L"FMediaTextureResource_Render hook executed for the first time");
  }
}

void EndMediaRenderScope() {
  if (g_mediaRenderThreadDepth > 0) --g_mediaRenderThreadDepth;
  g_inMediaRender = g_mediaRenderThreadDepth != 0;
}

void BeginMediaConversionScope(MediaConversionKind kind) {
  if (g_mediaConversionThreadDepth == 0) {
    if (g_conversionOutputs.capacity() < 16) g_conversionOutputs.reserve(16);
    g_conversionOutputs.clear();
  }
  ++g_mediaConversionThreadDepth;
  g_inMediaConversion = true;
  std::atomic<std::uint64_t>* counter = nullptr;
  const wchar_t* name = L"unknown";
  switch (kind) {
    case MediaConversionKind::ConvertMedia:
      counter = &g_convertMediaCalls;
      name = L"ConvertMedia";
      break;
    case MediaConversionKind::AlternateConvert:
      counter = &g_alternateConvertCalls;
      name = L"AlternateConvert";
      break;
    case MediaConversionKind::ExternalConvert:
      counter = &g_externalConvertCalls;
      name = L"ConvertMedia_ExternalTexture";
      break;
    case MediaConversionKind::ConvertCore:
      counter = &g_convertCoreCalls;
      name = L"ConvertCore";
      break;
  }
  if (counter) {
    const auto call = counter->fetch_add(1, std::memory_order_relaxed) + 1;
    if (call == 1) {
      LogInfo(L"narrow media conversion hook executed: {}", name);
    }
  }
}

void EndMediaConversionScope() {
  if (g_mediaConversionThreadDepth > 0) --g_mediaConversionThreadDepth;
  g_inMediaConversion = g_mediaConversionThreadDepth != 0;
  if (g_mediaConversionThreadDepth == 0 && !g_conversionOutputs.empty()) {
    // Keep the thread-local vector capacity across frames. Moving it into a
    // temporary here forced fresh allocations on the next conversion frame.
    InternalD3DScope scope;
    for (const auto& output : g_conversionOutputs) {
      Tracker().CommitConvertedFrame(
          output.resource.Get(), output.context, output.safeForEarlyProcessing);
    }
    g_conversionOutputs.clear();
  }
}

D3D11HookDiagnostics GetD3D11HookDiagnostics() {
  D3D11HookDiagnostics out;
  out.mediaRenderCalls = g_mediaRenderCalls.load(std::memory_order_relaxed);
  out.convertMediaCalls = g_convertMediaCalls.load(std::memory_order_relaxed);
  out.alternateConvertCalls =
      g_alternateConvertCalls.load(std::memory_order_relaxed);
  out.externalConvertCalls =
      g_externalConvertCalls.load(std::memory_order_relaxed);
  out.convertCoreCalls = g_convertCoreCalls.load(std::memory_order_relaxed);
  out.videoProcessorBltCalls =
      g_videoProcessorBltCalls.load(std::memory_order_relaxed);
  out.psSrvBindCalls = g_psSrvBindCalls.load(std::memory_order_relaxed);
  out.vsSrvBindCalls = g_vsSrvBindCalls.load(std::memory_order_relaxed);
  out.gsSrvBindCalls = g_gsSrvBindCalls.load(std::memory_order_relaxed);
  out.hsSrvBindCalls = g_hsSrvBindCalls.load(std::memory_order_relaxed);
  out.dsSrvBindCalls = g_dsSrvBindCalls.load(std::memory_order_relaxed);
  out.csSrvBindCalls = g_csSrvBindCalls.load(std::memory_order_relaxed);
  out.targetContextSrvBinds = g_targetContextSrvBinds.load(std::memory_order_relaxed);
  out.otherContextSrvBinds = g_otherContextSrvBinds.load(std::memory_order_relaxed);
  out.executeCommandListCalls = g_executeCommandListCalls.load(std::memory_order_relaxed);
  out.srvBindsInMediaRender =
      g_srvBindsInMediaRender.load(std::memory_order_relaxed);
  out.srvBindsInConversion =
      g_srvBindsInConversion.load(std::memory_order_relaxed);
  out.d3dWritesInMediaRender =
      g_d3dWritesInMediaRender.load(std::memory_order_relaxed);
  out.d3dWritesInConversion =
      g_d3dWritesInConversion.load(std::memory_order_relaxed);
  return out;
}

bool InstallD3D11ContextHooks(ID3D11DeviceContext* context) {
  if (!context) return false;
  g_targetContext = context;
  auto** vtable = *reinterpret_cast<void***>(context);
  g_immediateSrvTargets[0] = vtable[8];
  g_immediateSrvTargets[1] = vtable[25];
  g_immediateSrvTargets[2] = vtable[31];
  g_immediateSrvTargets[3] = vtable[59];
  g_immediateSrvTargets[4] = vtable[63];
  g_immediateSrvTargets[5] = vtable[67];

  struct HookDescriptor {
    std::size_t index;
    void* detour;
    void** original;
    const wchar_t* name;
  };

  const HookDescriptor hooks[] = {
      {8, reinterpret_cast<void*>(HookPSSetShaderResources),
       reinterpret_cast<void**>(&g_originalPSSetShaderResources),
       L"PSSetShaderResources"},
      {14, reinterpret_cast<void*>(HookMap),
       reinterpret_cast<void**>(&g_originalMap), L"Map"},
      {15, reinterpret_cast<void*>(HookUnmap),
       reinterpret_cast<void**>(&g_originalUnmap), L"Unmap"},
      {33, reinterpret_cast<void*>(HookOMSetRenderTargets),
       reinterpret_cast<void**>(&g_originalOMSetRenderTargets),
       L"OMSetRenderTargets"},
      {34, reinterpret_cast<void*>(HookOMSetRenderTargetsAndUavs),
       reinterpret_cast<void**>(&g_originalOMSetRenderTargetsAndUavs),
       L"OMSetRenderTargetsAndUnorderedAccessViews"},
      {46, reinterpret_cast<void*>(HookCopySubresourceRegion),
       reinterpret_cast<void**>(&g_originalCopySubresourceRegion),
       L"CopySubresourceRegion"},
      {47, reinterpret_cast<void*>(HookCopyResource),
       reinterpret_cast<void**>(&g_originalCopyResource), L"CopyResource"},
      {48, reinterpret_cast<void*>(HookUpdateSubresource),
       reinterpret_cast<void**>(&g_originalUpdateSubresource),
       L"UpdateSubresource"},
      {57, reinterpret_cast<void*>(HookResolveSubresource),
       reinterpret_cast<void**>(&g_originalResolveSubresource),
       L"ResolveSubresource"},
      {58, reinterpret_cast<void*>(HookExecuteCommandList),
       reinterpret_cast<void**>(&g_originalExecuteCommandList),
       L"ExecuteCommandList"},
      {67, reinterpret_cast<void*>(HookCSSetShaderResources),
       reinterpret_cast<void**>(&g_originalCSSetShaderResources),
       L"CSSetShaderResources"},
      {68, reinterpret_cast<void*>(HookCSSetUnorderedAccessViews),
       reinterpret_cast<void**>(&g_originalCSSetUnorderedAccessViews),
       L"CSSetUnorderedAccessViews"},
  };

  bool success = true;

  // Catch deferred contexts created after D3D11CreateDevice returns. Unreal
  // can record rendering commands on them, and their runtime method entry
  // points are not guaranteed to match the immediate-context vtable.
  ComPtr<ID3D11Device> device;
  context->GetDevice(&device);
  if (device) {
    auto** deviceVtable = *reinterpret_cast<void***>(device.Get());
    success = HookMethod(deviceVtable[27],
                         reinterpret_cast<void*>(HookCreateDeferredContext),
                         reinterpret_cast<void**>(&g_originalCreateDeferredContext),
                         L"ID3D11Device::CreateDeferredContext") && success;
  }

  for (const auto& hook : hooks) {
    success = HookMethod(vtable[hook.index], hook.detour, hook.original,
                         hook.name) && success;
  }
  success = InstallVideoContextHook(context) && success;

  if (success) {
    const MH_STATUS result = MH_EnableHook(MH_ALL_HOOKS);
    if (result != MH_OK && result != MH_ERROR_ENABLED) {
      LogWarn(L"MinHook enable failed ({})", static_cast<int>(result));
      success = false;
    }
  }
  return success;
}

}  // namespace hclr

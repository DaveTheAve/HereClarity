#include "MediaHook.h"

#include "D3D11Hooks.h"
#include "Log.h"

#include <MinHook.h>

namespace hclr {
namespace {
using MediaRenderFn = void (*)(void*, void*);
using ConversionFn = void (*)(void*, void*, void*, std::uintptr_t,
                              std::uintptr_t, std::uintptr_t,
                              std::uintptr_t, std::uintptr_t);

MediaRenderFn g_originalMediaRender = nullptr;
ConversionFn g_originalConvertMedia = nullptr;
ConversionFn g_originalAlternateConvert = nullptr;
ConversionFn g_originalExternalConvert = nullptr;
ConversionFn g_originalConvertCore = nullptr;

class MediaRenderScope {
 public:
  MediaRenderScope() { BeginMediaRenderScope(); }
  ~MediaRenderScope() { EndMediaRenderScope(); }
  MediaRenderScope(const MediaRenderScope&) = delete;
  MediaRenderScope& operator=(const MediaRenderScope&) = delete;
};

class MediaConversionScope {
 public:
  explicit MediaConversionScope(MediaConversionKind kind) {
    BeginMediaConversionScope(kind);
  }
  ~MediaConversionScope() { EndMediaConversionScope(); }
  MediaConversionScope(const MediaConversionScope&) = delete;
  MediaConversionScope& operator=(const MediaConversionScope&) = delete;
};

void HookMediaRender(void* self, void* args) {
  MediaRenderScope scope;
  g_originalMediaRender(self, args);
}

#define HCLR_CONVERSION_DETOUR(Name, Kind, Original)                              \
  void Name(void* a1, void* a2, void* a3, std::uintptr_t a4,                    \
            std::uintptr_t a5, std::uintptr_t a6, std::uintptr_t a7,             \
            std::uintptr_t a8) {                                                  \
    MediaConversionScope scope(Kind);                                             \
    Original(a1, a2, a3, a4, a5, a6, a7, a8);                                   \
  }

HCLR_CONVERSION_DETOUR(HookConvertMedia, MediaConversionKind::ConvertMedia,
                       g_originalConvertMedia)
HCLR_CONVERSION_DETOUR(HookAlternateConvert,
                       MediaConversionKind::AlternateConvert,
                       g_originalAlternateConvert)
HCLR_CONVERSION_DETOUR(HookExternalConvert,
                       MediaConversionKind::ExternalConvert,
                       g_originalExternalConvert)
HCLR_CONVERSION_DETOUR(HookConvertCore, MediaConversionKind::ConvertCore,
                       g_originalConvertCore)

#undef HCLR_CONVERSION_DETOUR

bool InstallOne(HMODULE base, const SignatureTarget& signature,
                void* detour, void** original, const wchar_t* name,
                std::uintptr_t* installedAddress = nullptr) {
  void* found = FindPatternInTextSection(base, signature.pattern);
  if (!found) {
    LogWarn(L"{} signature not found", name);
    return false;
  }
  auto* target = reinterpret_cast<std::uint8_t*>(found) + signature.offset;
  const MH_STATUS create = MH_CreateHook(target, detour, original);
  if (create != MH_OK && create != MH_ERROR_ALREADY_CREATED) {
    LogWarn(L"{} hook creation failed ({})", name, static_cast<int>(create));
    return false;
  }
  const MH_STATUS enable = MH_EnableHook(target);
  if (enable != MH_OK && enable != MH_ERROR_ENABLED) {
    LogWarn(L"{} hook enable failed ({})", name, static_cast<int>(enable));
    return false;
  }
  if (installedAddress) {
    *installedAddress = reinterpret_cast<std::uintptr_t>(target);
  }
  return true;
}
}  // namespace

bool InstallMediaRenderHook(const BuildProfile& profile) {
  HMODULE base = GetModuleHandleW(nullptr);
  std::uintptr_t broadAddress = 0;
  const bool broad = InstallOne(
      base, profile.mediaTextureRender, reinterpret_cast<void*>(HookMediaRender),
      reinterpret_cast<void**>(&g_originalMediaRender),
      L"FMediaTextureResource_Render", &broadAddress);

  const bool convert = InstallOne(
      base, profile.convertMedia, reinterpret_cast<void*>(HookConvertMedia),
      reinterpret_cast<void**>(&g_originalConvertMedia), L"ConvertMedia");
  const bool alternate = InstallOne(
      base, profile.alternateConvert,
      reinterpret_cast<void*>(HookAlternateConvert),
      reinterpret_cast<void**>(&g_originalAlternateConvert),
      L"AlternateConvert");
  const bool external = InstallOne(
      base, profile.externalConvert,
      reinterpret_cast<void*>(HookExternalConvert),
      reinterpret_cast<void**>(&g_originalExternalConvert),
      L"ConvertMedia_ExternalTexture");
  const bool core = InstallOne(
      base, profile.convertCore, reinterpret_cast<void*>(HookConvertCore),
      reinterpret_cast<void**>(&g_originalConvertCore), L"ConvertCore");

  if (broad) {
    LogInfo(L"media texture render hook installed at 0x{:X}", broadAddress);
  }
  if (convert && alternate && external && core) {
    LogInfo(L"narrow media-conversion hooks installed");
  }

  // For a known profile, all signatures are intentionally validated and are
  // required. Failing closed is safer than silently running against a partial
  // reverse-engineering profile.
  return broad && convert && alternate && external && core;
}

}  // namespace hclr

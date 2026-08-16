#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <cstring>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hclr {
using Microsoft::WRL::ComPtr;
inline constexpr wchar_t kProductName[] = L"HereClarity";
#ifndef HCLR_VERSION
#define HCLR_VERSION "0.5.0-alpha"
#endif
inline std::wstring VersionW() {
  constexpr char version[] = HCLR_VERSION;
  return std::wstring(version, version + sizeof(version) - 1);
}
}

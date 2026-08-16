#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "uxtheme.lib")

namespace fs = std::filesystem;

namespace {
constexpr wchar_t kAppVersion[] = L"0.5.0-alpha";
constexpr wchar_t kWindowClassName[] = L"HereClarityConfigModern";
constexpr wchar_t kConfigMutexName[] = L"Local\\HereClarityConfig.Singleton.v1";
constexpr int kWindowWidth = 1216;
constexpr int kWindowHeight = 920;
constexpr int kMinWindowWidth = 1040;
constexpr int kMinWindowHeight = 790;
constexpr UINT_PTR kStatusTimer = 1;
constexpr UINT_PTR kApplyTimer = 2;
constexpr UINT kApplyDelayMs = 120;

constexpr COLORREF kBg = RGB(16, 18, 22);
constexpr COLORREF kHeader = RGB(21, 24, 31);
constexpr COLORREF kHeaderAccent = RGB(29, 35, 46);
constexpr COLORREF kCard = RGB(28, 32, 40);
constexpr COLORREF kCardSelected = RGB(38, 45, 58);
constexpr COLORREF kBorder = RGB(60, 68, 84);
constexpr COLORREF kText = RGB(244, 247, 251);
constexpr COLORREF kMuted = RGB(172, 180, 197);
constexpr COLORREF kDim = RGB(128, 138, 156);
constexpr COLORREF kAccent = RGB(109, 140, 255);
constexpr COLORREF kAccent2 = RGB(87, 205, 255);
constexpr COLORREF kGood = RGB(88, 214, 160);
constexpr COLORREF kWarn = RGB(255, 198, 96);
constexpr COLORREF kDanger = RGB(255, 98, 120);
constexpr COLORREF kPillBackground = RGB(22, 55, 47);

// Controls.
HWND g_window{};
HWND g_cleanup{};
HWND g_hdr{};
HWND g_bypass{};
HWND g_redTint{};
HWND g_statusPill{};
HWND g_activePreset{};
HWND g_applyState{};
HWND g_statusBackend{};
HWND g_statusVideo{};
HWND g_statusFrames{};
HWND g_statusSettings{};
HWND g_statusProof{};

struct SliderRow {
  HWND slider{};
  HWND value{};
  int minimum = 0;
  int maximum = 100;
  bool scale = false;
};
SliderRow g_denoise;
SliderRow g_deband;
SliderRow g_deblock;
SliderRow g_dering;
SliderRow g_clarity;
SliderRow g_scale;

std::array<HWND, 6> g_presetButtons{};
std::array<HWND, 5> g_modeButtons{};
std::array<HWND, 4> g_proofButtons{};

HFONT g_fontTitle{};
HFONT g_fontSubtitle{};
HFONT g_fontHeading{};
HFONT g_fontBody{};
HFONT g_fontSmall{};
HFONT g_fontButton{};
HFONT g_fontMono{};
HBRUSH g_backgroundBrush{};
std::unordered_map<COLORREF, HBRUSH> g_brushCache;

bool g_loading = false;
bool g_sourceDirty = false;
UINT g_dpi = USER_DEFAULT_SCREEN_DPI;
std::chrono::steady_clock::time_point g_applyMessageUntil{};

int Ui(int value) {
  return MulDiv(value, static_cast<int>(g_dpi), USER_DEFAULT_SCREEN_DPI);
}

RECT UiRect(int left, int top, int right, int bottom) {
  return RECT{Ui(left), Ui(top), Ui(right), Ui(bottom)};
}

struct LayoutItem {
  HWND hwnd{};
  RECT logical{};
};

std::vector<LayoutItem> g_layoutItems;
double g_resizeScaleX = 1.0;
double g_resizeScaleY = 1.0;
ULONG_PTR g_gdiplusToken{};

void RememberLayout(HWND hwnd, int x, int y, int width, int height) {
  if (!hwnd) return;
  g_layoutItems.push_back(LayoutItem{
      hwnd, RECT{x, y, x + width, y + height}});
}

void UpdateResizeScale(HWND parent) {
  RECT client{};
  GetClientRect(parent, &client);
  const double baseWidth = static_cast<double>(Ui(kWindowWidth));
  const double baseHeight = static_cast<double>(Ui(kWindowHeight));
  g_resizeScaleX = baseWidth > 0.0
      ? std::max(0.01, static_cast<double>(client.right) / baseWidth) : 1.0;
  g_resizeScaleY = baseHeight > 0.0
      ? std::max(0.01, static_cast<double>(client.bottom) / baseHeight) : 1.0;
}

int LayoutX(int logical) {
  return static_cast<int>(std::lround(
      static_cast<double>(Ui(logical)) * g_resizeScaleX));
}

int LayoutY(int logical) {
  return static_cast<int>(std::lround(
      static_cast<double>(Ui(logical)) * g_resizeScaleY));
}

RECT LayoutRect(int left, int top, int right, int bottom) {
  return RECT{LayoutX(left), LayoutY(top), LayoutX(right), LayoutY(bottom)};
}

void LayoutControls(HWND parent) {
  UpdateResizeScale(parent);
  HDWP batch = BeginDeferWindowPos(
      static_cast<int>(std::max<std::size_t>(1, g_layoutItems.size())));
  for (const auto& item : g_layoutItems) {
    const RECT rect = LayoutRect(item.logical.left, item.logical.top,
                                 item.logical.right, item.logical.bottom);
    const int width = std::max(1, static_cast<int>(rect.right - rect.left));
    const int height = std::max(1, static_cast<int>(rect.bottom - rect.top));
    if (batch) {
      batch = DeferWindowPos(batch, item.hwnd, nullptr, rect.left, rect.top,
                             width, height,
                             SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
      SetWindowPos(item.hwnd, nullptr, rect.left, rect.top, width, height,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
  if (batch) EndDeferWindowPos(batch);
}

void SetApplyMessage(const wchar_t* text, int milliseconds = 1400) {
  if (!g_applyState) return;
  SetWindowTextW(g_applyState, text);
  g_applyMessageUntil = std::chrono::steady_clock::now() +
      std::chrono::milliseconds(milliseconds);
}

struct ButtonMeta {
  std::wstring title;
  std::wstring subtitle;
  enum class Role { Preset, Mode, Proof, Toggle, Utility, Danger } role;
  int index = 0;
};
std::map<HWND, ButtonMeta> g_buttonMeta;
struct LabelStyle {
  COLORREF foreground = kText;
  COLORREF background = kCard;
};
std::map<HWND, LabelStyle> g_labelStyles;

struct SourcePreset {
  const wchar_t* name;
  const wchar_t* subtitle;
  const wchar_t* mode;
  float denoise;
  float deband;
  float deblock;
  float dering;
  float scale;
  float clarity;
  int autoLimit;
};

constexpr SourcePreset kPresets[] = {
    {L"Balanced", L"A gentle everyday cleanup", L"Auto",
     0.10f, 0.08f, 0.10f, 0.08f, 1.20f, 0.28f, 4096},
    {L"Compression Rescue", L"Bad bitrate, ringing and gradients", L"CAS",
     0.24f, 0.28f, 0.55f, 0.32f, 1.00f, 0.22f, 4096},
    {L"Blocky / Low Bitrate", L"Aggressive macroblock repair", L"CAS",
     0.20f, 0.18f, 0.78f, 0.38f, 1.00f, 0.15f, 4096},
    {L"Soft / Blurry", L"Clean source that needs detail", L"CAS",
     0.04f, 0.04f, 0.06f, 0.08f, 1.00f, 0.48f, 4096},
    {L"Cleanup Only", L"Artifacts only; no added sharpness", L"CAS",
     0.34f, 0.34f, 0.60f, 0.34f, 1.00f, 0.00f, 4096},
    {L"Low-Res Upscale", L"For genuinely low-resolution video", L"Auto",
     0.12f, 0.12f, 0.18f, 0.10f, 1.33f, 0.30f, 4096},
};

fs::path Root() {
  wchar_t buffer[32768]{};
  GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
  return fs::path(buffer).parent_path();
}
fs::path Ini() { return Root() / L"HereClarity.ini"; }

bool StatusFileFresh(const fs::path& path, ULONGLONG maxAgeMs = 2500ULL) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
    return false;
  }
  FILETIME now{};
  GetSystemTimeAsFileTime(&now);
  ULARGE_INTEGER now64{};
  now64.LowPart = now.dwLowDateTime;
  now64.HighPart = now.dwHighDateTime;
  ULARGE_INTEGER write64{};
  write64.LowPart = data.ftLastWriteTime.dwLowDateTime;
  write64.HighPart = data.ftLastWriteTime.dwHighDateTime;
  if (now64.QuadPart <= write64.QuadPart) return true;
  const ULONGLONG age100ns = now64.QuadPart - write64.QuadPart;
  return age100ns <= (maxAgeMs * 10000ULL);
}

void ActivateExistingWindow(HWND window) {
  if (!window) return;
  ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
  BringWindowToTop(window);
  SetForegroundWindow(window);
  SetActiveWindow(window);
}

bool FocusExistingWindow() {
  HWND existing = FindWindowW(kWindowClassName, nullptr);
  if (!existing) return false;
  ActivateExistingWindow(existing);
  return true;
}


std::wstring ReadIni(const wchar_t* section, const wchar_t* key,
                     const wchar_t* fallback = L"") {
  wchar_t buffer[512]{};
  GetPrivateProfileStringW(section, key, fallback, buffer,
                           static_cast<DWORD>(std::size(buffer)), Ini().c_str());
  return buffer;
}

bool ReadBool(const wchar_t* section, const wchar_t* key, bool fallback) {
  const auto value = ReadIni(section, key, fallback ? L"1" : L"0");
  return value == L"1" || _wcsicmp(value.c_str(), L"true") == 0 ||
         _wcsicmp(value.c_str(), L"yes") == 0 ||
         _wcsicmp(value.c_str(), L"on") == 0;
}

float ReadFloat(const wchar_t* section, const wchar_t* key, float fallback) {
  try {
    return std::stof(ReadIni(section, key, std::to_wstring(fallback).c_str()));
  } catch (...) {
    return fallback;
  }
}

void Put(const wchar_t* section, const wchar_t* key,
         const std::wstring& value) {
  WritePrivateProfileStringW(section, key, value.c_str(), Ini().c_str());
}

std::wstring PercentText(int value) {
  return std::to_wstring(value) + L"%";
}

std::wstring ScaleText(int value) {
  std::wostringstream out;
  out << std::fixed << std::setprecision(2)
      << static_cast<double>(value) / 100.0 << L"×";
  return out.str();
}

HFONT MakeFont(int points, int weight, const wchar_t* face = L"Segoe UI Variable") {
  const int height = -MulDiv(points, static_cast<int>(g_dpi), 72);
  HFONT font = CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
  if (!font && wcscmp(face, L"Segoe UI") != 0) {
    return MakeFont(points, weight, L"Segoe UI");
  }
  return font;
}

HBRUSH BrushFor(COLORREF color) {
  if (auto it = g_brushCache.find(color); it != g_brushCache.end()) {
    return it->second;
  }
  HBRUSH brush = CreateSolidBrush(color);
  g_brushCache.emplace(color, brush);
  return brush;
}

HWND Label(HWND parent, const wchar_t* text, int x, int y, int width,
           int height, HFONT font, COLORREF color = kText,
           DWORD style = SS_LEFT, COLORREF background = kCard) {
  HWND control = CreateWindowExW(0, L"STATIC", text,
      WS_CHILD | WS_VISIBLE | SS_NOPREFIX | style, x, y, width, height, parent,
      nullptr, nullptr, nullptr);
  SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  g_labelStyles[control] = LabelStyle{color, background};
  RememberLayout(control, x, y, width, height);
  return control;
}

HWND OwnerButton(HWND parent, int id, const wchar_t* title,
                 const wchar_t* subtitle, ButtonMeta::Role role,
                 int index, int x, int y, int width, int height) {
  HWND control = CreateWindowExW(0, L"BUTTON", L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
      x, y, width, height, parent,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
  g_buttonMeta.emplace(control, ButtonMeta{title, subtitle, role, index});
  RememberLayout(control, x, y, width, height);
  return control;
}

SliderRow Slider(HWND parent, int id, int x, int y, int width,
                 int minimum, int maximum, bool scale) {
  SliderRow row;
  row.minimum = minimum;
  row.maximum = maximum;
  row.scale = scale;
  row.slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
      x, y, width, 34, parent,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
  RememberLayout(row.slider, x, y, width, 34);
  SendMessageW(row.slider, TBM_SETRANGE, TRUE, MAKELONG(minimum, maximum));
  SendMessageW(row.slider, TBM_SETLINESIZE, 0, scale ? 5 : 2);
  SendMessageW(row.slider, TBM_SETPAGESIZE, 0, scale ? 10 : 10);
  SetWindowTheme(row.slider, L"", L"");
  row.value = Label(parent, L"0%", x + width + 10, y + 4, 68, 24,
                    g_fontButton, kAccent2, SS_RIGHT);
  return row;
}

void SetSlider(SliderRow& row, int value) {
  value = std::clamp(value, row.minimum, row.maximum);
  SendMessageW(row.slider, TBM_SETPOS, TRUE, value);
  const auto text = row.scale ? ScaleText(value) : PercentText(value);
  SetWindowTextW(row.value, text.c_str());
}

int SliderValue(const SliderRow& row) {
  return static_cast<int>(SendMessageW(row.slider, TBM_GETPOS, 0, 0));
}

void RefreshSliderLabels() {
  for (auto* row : {&g_denoise, &g_deband, &g_deblock, &g_dering,
                    &g_clarity, &g_scale}) {
    const int value = SliderValue(*row);
    const auto text = row->scale ? ScaleText(value) : PercentText(value);
    SetWindowTextW(row->value, text.c_str());
  }
}

int ModeIndex(const std::wstring& mode) {
  if (_wcsicmp(mode.c_str(), L"RTX") == 0 ||
      _wcsicmp(mode.c_str(), L"RTX VSR") == 0) return 1;
  if (_wcsicmp(mode.c_str(), L"FSR") == 0 ||
      _wcsicmp(mode.c_str(), L"FSR1") == 0) return 2;
  if (_wcsicmp(mode.c_str(), L"CAS") == 0) return 3;
  if (_wcsicmp(mode.c_str(), L"Off") == 0) return 4;
  return 0;
}

const wchar_t* ModeValue(int index) {
  switch (index) {
    case 1: return L"RTX";
    case 2: return L"FSR1";
    case 3: return L"CAS";
    case 4: return L"Off";
    default: return L"Auto";
  }
}

int ProofIndex(const std::wstring& proof) {
  if (_wcsicmp(proof.c_str(), L"Split") == 0) return 1;
  if (_wcsicmp(proof.c_str(), L"Difference") == 0) return 2;
  if (_wcsicmp(proof.c_str(), L"Flicker") == 0) return 3;
  return 0;
}

const wchar_t* ProofValue(int index) {
  switch (index) {
    case 1: return L"Split";
    case 2: return L"Difference";
    case 3: return L"Flicker";
    default: return L"Off";
  }
}

void FlushIni() {
  WritePrivateProfileStringW(nullptr, nullptr, nullptr, Ini().c_str());
}

void InvalidateControls() {
  for (const auto& [control, _] : g_buttonMeta) InvalidateRect(control, nullptr, TRUE);
  InvalidateRect(g_window, nullptr, FALSE);
}

void LoadControls() {
  g_loading = true;
  SetSlider(g_denoise, static_cast<int>(std::lround(
      ReadFloat(L"Enhancement", L"DenoiseStrength", 0.10f) * 100.0f)));
  SetSlider(g_deband, static_cast<int>(std::lround(
      ReadFloat(L"Enhancement", L"DebandStrength", 0.08f) * 100.0f)));
  SetSlider(g_deblock, static_cast<int>(std::lround(
      ReadFloat(L"Enhancement", L"DeblockStrength", 0.10f) * 100.0f)));
  SetSlider(g_dering, static_cast<int>(std::lround(
      ReadFloat(L"Enhancement", L"DeringStrength", 0.08f) * 100.0f)));
  SetSlider(g_clarity, static_cast<int>(std::lround(
      ReadFloat(L"Enhancement", L"CASStrength", 0.28f) * 100.0f)));
  SetSlider(g_scale, static_cast<int>(std::lround(
      ReadFloat(L"Enhancement", L"UpscaleScale", 1.20f) * 100.0f)));
  const auto preset = ReadIni(L"Enhancement", L"Preset", L"Custom");
  const std::wstring active = L"ACTIVE PRESET  •  " + preset;
  SetWindowTextW(g_activePreset, active.c_str());

  if (g_cleanup) {
    g_buttonMeta[g_cleanup].title = ReadBool(L"Enhancement", L"Cleanup", true)
        ? L"CLEANUP ON" : L"CLEANUP OFF";
  }
  if (g_hdr) {
    g_buttonMeta[g_hdr].title = ReadBool(L"RTXVideo", L"HDR", false)
        ? L"RTX HDR ON" : L"RTX HDR OFF";
  }
  if (g_bypass) {
    g_buttonMeta[g_bypass].title =
        ModeIndex(ReadIni(L"Enhancement", L"Mode", L"Auto")) == 4
            ? L"A/B: BYPASSED" : L"A/B: ENHANCED";
  }
  if (g_redTint) {
    g_buttonMeta[g_redTint].title = ReadBool(L"Diagnostics", L"RedTint", false)
        ? L"RED TEST ON" : L"RED TEST OFF";
  }
  g_loading = false;
  InvalidateControls();
}

void ApplyControls(bool sourceChanged) {
  if (g_loading) return;
  if (sourceChanged) Put(L"Enhancement", L"Preset", L"Custom");

  Put(L"Enhancement", L"Cleanup",
      ReadBool(L"Enhancement", L"Cleanup", true) ? L"1" : L"0");
  Put(L"Enhancement", L"DenoiseStrength",
      std::to_wstring(SliderValue(g_denoise) / 100.0f));
  Put(L"Enhancement", L"DebandStrength",
      std::to_wstring(SliderValue(g_deband) / 100.0f));
  Put(L"Enhancement", L"DeblockStrength",
      std::to_wstring(SliderValue(g_deblock) / 100.0f));
  Put(L"Enhancement", L"DeringStrength",
      std::to_wstring(SliderValue(g_dering) / 100.0f));
  Put(L"Enhancement", L"CASStrength",
      std::to_wstring(SliderValue(g_clarity) / 100.0f));
  Put(L"Enhancement", L"RCASStrength",
      std::to_wstring(SliderValue(g_clarity) / 100.0f));
  Put(L"Enhancement", L"UpscaleScale",
      std::to_wstring(SliderValue(g_scale) / 100.0f));
  Put(L"Enhancement", L"AllowHighResAutoUpscale", L"0");
  Put(L"Advanced", L"ConfigPollMs", L"100");
  FlushIni();

  const auto preset = ReadIni(L"Enhancement", L"Preset", L"Custom");
  const std::wstring active = L"ACTIVE PRESET  •  " + preset;
  SetWindowTextW(g_activePreset, active.c_str());
  SetApplyMessage(L"APPLIED LIVE");
  InvalidateControls();
}

void ScheduleApply(bool sourceChanged) {
  if (g_loading) return;
  g_sourceDirty = g_sourceDirty || sourceChanged;
  SetApplyMessage(L"APPLYING…", 500);
  KillTimer(g_window, kApplyTimer);
  SetTimer(g_window, kApplyTimer, kApplyDelayMs, nullptr);
}

void ApplyPreset(const SourcePreset& preset) {
  Put(L"Enhancement", L"Preset", preset.name);
  Put(L"Enhancement", L"Mode", preset.mode);
  Put(L"Enhancement", L"LastMode", preset.mode);
  Put(L"Enhancement", L"FallbackOnUnavailable", L"1");
  Put(L"Enhancement", L"Cleanup", L"1");
  Put(L"Enhancement", L"CleanupBeforeRTX", L"0");
  Put(L"Enhancement", L"DenoiseStrength", std::to_wstring(preset.denoise));
  Put(L"Enhancement", L"DebandStrength", std::to_wstring(preset.deband));
  Put(L"Enhancement", L"DeblockStrength", std::to_wstring(preset.deblock));
  Put(L"Enhancement", L"DeringStrength", std::to_wstring(preset.dering));
  Put(L"Enhancement", L"UpscaleScale", std::to_wstring(preset.scale));
  Put(L"Enhancement", L"CASStrength", std::to_wstring(preset.clarity));
  Put(L"Enhancement", L"RCASStrength", std::to_wstring(preset.clarity));
  Put(L"Enhancement", L"AutoUpscaleMaxInputWidth",
      std::to_wstring(preset.autoLimit));
  Put(L"Enhancement", L"AllowHighResAutoUpscale", L"0");
  Put(L"RTXVideo", L"VSR", L"1");
  Put(L"Diagnostics", L"RedTint", L"0");
  Put(L"Diagnostics", L"ProofMode", L"Off");
  Put(L"Diagnostics", L"AggressiveWholeSceneProbe", L"0");
  FlushIni();
  LoadControls();
  SetApplyMessage(L"PRESET APPLIED");
  MessageBeep(MB_OK);
}

void ApplyExtremeProof() {
  Put(L"Enhancement", L"Preset", L"Diagnostic Extreme");
  Put(L"Enhancement", L"Mode", L"CAS");
  Put(L"Enhancement", L"LastMode", L"CAS");
  Put(L"Enhancement", L"Cleanup", L"1");
  Put(L"Enhancement", L"DenoiseStrength", L"1.0");
  Put(L"Enhancement", L"DebandStrength", L"1.0");
  Put(L"Enhancement", L"DeblockStrength", L"1.0");
  Put(L"Enhancement", L"DeringStrength", L"1.0");
  Put(L"Enhancement", L"CASStrength", L"0.0");
  Put(L"Enhancement", L"RCASStrength", L"0.0");
  Put(L"Enhancement", L"UpscaleScale", L"1.0");
  Put(L"Diagnostics", L"RedTint", L"0");
  Put(L"Diagnostics", L"ProofMode", L"Split");
  FlushIni();
  LoadControls();
  SetApplyMessage(L"EXTREME TEST ACTIVE", 1800);
  MessageBeep(MB_ICONEXCLAMATION);
}

void SetMode(int index) {
  Put(L"Enhancement", L"Preset", L"Custom");
  Put(L"Enhancement", L"Mode", ModeValue(index));
  if (index != 4) Put(L"Enhancement", L"LastMode", ModeValue(index));
  FlushIni();
  LoadControls();
}

void SetProof(int index) {
  if (index != 0 &&
      ModeIndex(ReadIni(L"Enhancement", L"Mode", L"Auto")) == 4) {
    auto previous = ReadIni(L"Enhancement", L"LastMode", L"Auto");
    if (previous.empty() || _wcsicmp(previous.c_str(), L"Off") == 0) {
      previous = L"Auto";
    }
    Put(L"Enhancement", L"Mode", previous);
  }
  Put(L"Diagnostics", L"ProofMode", ProofValue(index));
  Put(L"Diagnostics", L"RedTint", L"0");
  FlushIni();
  LoadControls();
  SetApplyMessage(index == 0 ? L"PROOF OFF" : L"PROOF ACTIVE");
}

void ToggleIniBool(const wchar_t* section, const wchar_t* key,
                   bool fallback, bool sourceChanged = false) {
  const bool current = ReadBool(section, key, fallback);
  Put(section, key, current ? L"0" : L"1");
  if (sourceChanged) Put(L"Enhancement", L"Preset", L"Custom");
  FlushIni();
  LoadControls();
}

std::wstring ReadFile(const fs::path& path) {
  std::wifstream input(path);
  if (!input) return {};
  std::wstringstream out;
  out << input.rdbuf();
  return out.str();
}

std::wstring JsonString(const std::wstring& json, const wchar_t* key) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  auto pos = json.find(needle);
  if (pos == std::wstring::npos) return {};
  pos = json.find(L':', pos + needle.size());
  if (pos == std::wstring::npos) return {};
  pos = json.find(L'\"', pos + 1);
  if (pos == std::wstring::npos) return {};
  const auto end = json.find(L'\"', pos + 1);
  if (end == std::wstring::npos) return {};
  return json.substr(pos + 1, end - pos - 1);
}

std::uint64_t JsonUInt(const std::wstring& json, const wchar_t* key) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  auto pos = json.find(needle);
  if (pos == std::wstring::npos) return 0;
  pos = json.find(L':', pos + needle.size());
  if (pos == std::wstring::npos) return 0;
  while (++pos < json.size() && iswspace(json[pos])) {}
  try { return std::stoull(json.substr(pos)); } catch (...) { return 0; }
}

bool JsonBool(const std::wstring& json, const wchar_t* key) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  auto pos = json.find(needle);
  if (pos == std::wstring::npos) return false;
  pos = json.find(L':', pos + needle.size());
  if (pos == std::wstring::npos) return false;
  const auto tail = json.substr(pos + 1, 8);
  return tail.find(L"true") != std::wstring::npos;
}

double JsonFloat(const std::wstring& json, const wchar_t* key,
                 double fallback) {
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  auto pos = json.find(needle);
  if (pos == std::wstring::npos) return fallback;
  pos = json.find(L':', pos + needle.size());
  if (pos == std::wstring::npos) return fallback;
  const wchar_t* start = json.c_str() + pos + 1;
  while (*start && std::iswspace(*start)) ++start;
  wchar_t* end = nullptr;
  const double value = std::wcstod(start, &end);
  return end == start ? fallback : value;
}

std::array<unsigned, 2> JsonPair(const std::wstring& json, const wchar_t* key) {
  std::array<unsigned, 2> result{};
  const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
  auto pos = json.find(needle);
  if (pos == std::wstring::npos) return result;
  pos = json.find(L'[', pos + needle.size());
  const auto comma = json.find(L',', pos + 1);
  const auto end = json.find(L']', comma + 1);
  if (pos == std::wstring::npos || comma == std::wstring::npos ||
      end == std::wstring::npos) return result;
  try {
    result[0] = static_cast<unsigned>(std::stoul(json.substr(pos + 1, comma - pos - 1)));
    result[1] = static_cast<unsigned>(std::stoul(json.substr(comma + 1, end - comma - 1)));
  } catch (...) {}
  return result;
}

void RefreshStatus() {
  if (g_applyState && g_applyMessageUntil.time_since_epoch().count() != 0 &&
      std::chrono::steady_clock::now() >= g_applyMessageUntil) {
    SetWindowTextW(g_applyState, L"AUTO-APPLY • ON");
    g_applyMessageUntil = {};
  }
  const auto statusPath = Root() / L"HereClarity.status.json";
  const auto json = ReadFile(statusPath);
  if (json.empty() || !StatusFileFresh(statusPath)) {
    SetWindowTextW(g_statusPill, L"IDLE • NO LIVE SESSION");
    SetWindowTextW(g_statusBackend, L"HereSphere is not connected");
    SetWindowTextW(g_statusVideo, L"Launch HereSphere and play a video to begin");
    SetWindowTextW(g_statusFrames, L"0 processed frames");
    SetWindowTextW(g_statusProof, L"Proof: Off");
    SetWindowTextW(g_statusSettings, L"Waiting for a live session");
    return;
  }

  const auto backend = JsonString(json, L"activeBackend");
  const auto preset = JsonString(json, L"configuredPreset");
  const auto proof = JsonString(json, L"proofMode");
  const auto buildName = JsonString(json, L"buildName");
  const auto buildHash = JsonString(json, L"buildHash");
  const auto detail = JsonString(json, L"detail");
  const auto input = JsonPair(json, L"input");
  const auto output = JsonPair(json, L"output");
  const auto frames = JsonUInt(json, L"enhancedFrames");
  const auto proofFrames = JsonUInt(json, L"proofFrames");
  const bool supportedBuild = JsonBool(json, L"supportedBuild");
  const bool hook = JsonBool(json, L"mediaHook") && JsonBool(json, L"d3d11Hook");
  const bool proofActive = JsonBool(json, L"proofActive");

  if (!supportedBuild) {
    SetWindowTextW(g_statusPill, L"BLOCKED • UNSUPPORTED HERESPHERE BUILD");
    SetWindowTextW(g_statusBackend,
        L"Enhancement disabled — no compatible media signature");
    SetWindowTextW(g_statusVideo,
        buildName.empty() ? L"Unknown HereSphere build" : buildName.c_str());
    std::wstring hashText = L"SHA-256 unavailable";
    if (!buildHash.empty()) {
      hashText = L"SHA-256 " + buildHash.substr(0, std::min<std::size_t>(16, buildHash.size())) + L"…";
    }
    SetWindowTextW(g_statusFrames, hashText.c_str());
    SetWindowTextW(g_statusProof, L"Proof: unavailable");
    SetWindowTextW(g_statusSettings,
        detail.empty() ? L"HereClarity failed closed; add a compatible signature." : detail.c_str());
    return;
  }

  SetWindowTextW(g_statusPill,
      hook && input[0]
          ? (frames > 0 ? L"LIVE • PROCESSING VIDEO" : L"LIVE • VIDEO DETECTED")
          : L"CONNECTED • WAITING FOR VIDEO");
  SetWindowTextW(g_statusBackend,
      backend.empty() ? L"No enhancement output yet" : backend.c_str());

  std::wostringstream video;
  if (input[0]) {
    video << input[0] << L"×" << input[1] << L"  →  "
          << output[0] << L"×" << output[1];
  } else {
    video << L"No video texture identified";
  }
  SetWindowTextW(g_statusVideo, video.str().c_str());

  std::wostringstream frameText;
  frameText << frames << L" processed frames";
  SetWindowTextW(g_statusFrames, frameText.str().c_str());

  // Use the values the injected runtime actually loaded, not merely what is
  // currently written to disk. This makes the panel a trustworthy confirmation
  // that a slider/preset reached the processing thread.
  const int denoise = static_cast<int>(std::lround(JsonFloat(
      json, L"denoise", ReadFloat(L"Enhancement", L"DenoiseStrength", 0.0f)) * 100.0));
  const int deband = static_cast<int>(std::lround(JsonFloat(
      json, L"deband", ReadFloat(L"Enhancement", L"DebandStrength", 0.0f)) * 100.0));
  const int deblock = static_cast<int>(std::lround(JsonFloat(
      json, L"deblock", ReadFloat(L"Enhancement", L"DeblockStrength", 0.0f)) * 100.0));
  const int dering = static_cast<int>(std::lround(JsonFloat(
      json, L"dering", ReadFloat(L"Enhancement", L"DeringStrength", 0.0f)) * 100.0));
  const int clarity = static_cast<int>(std::lround(JsonFloat(
      json, L"clarity", ReadFloat(L"Enhancement", L"CASStrength", 0.0f)) * 100.0));
  std::wostringstream settings;
  settings << L"Denoise " << denoise << L"%   •   Deband " << deband
           << L"%   •   Deblock " << deblock << L"%   •   Dering "
           << dering << L"%   •   Clarity " << clarity << L"%";
  SetWindowTextW(g_statusSettings, settings.str().c_str());

  std::wstring proofText = L"Proof: " + (proof.empty() ? L"Off" : proof);
  if (proofActive) {
    proofText += L" • ACTIVE • " + std::to_wstring(proofFrames) + L" frames";
  }
  SetWindowTextW(g_statusProof, proofText.c_str());

  const std::wstring active = L"ACTIVE PRESET  •  " +
      (preset.empty() ? ReadIni(L"Enhancement", L"Preset", L"Custom") : preset);
  SetWindowTextW(g_activePreset, active.c_str());
  InvalidateRect(g_window, nullptr, FALSE);
}

bool IsButtonSelected(const ButtonMeta& meta) {
  switch (meta.role) {
    case ButtonMeta::Role::Preset:
      return _wcsicmp(ReadIni(L"Enhancement", L"Preset", L"Custom").c_str(),
                      meta.title.c_str()) == 0;
    case ButtonMeta::Role::Mode:
      return ModeIndex(ReadIni(L"Enhancement", L"Mode", L"Auto")) == meta.index;
    case ButtonMeta::Role::Proof:
      return ProofIndex(ReadIni(L"Diagnostics", L"ProofMode", L"Off")) == meta.index;
    case ButtonMeta::Role::Toggle:
      if (meta.index == 1) return ReadBool(L"Enhancement", L"Cleanup", true);
      if (meta.index == 2) return ReadBool(L"RTXVideo", L"HDR", false);
      if (meta.index == 3) return ReadBool(L"Diagnostics", L"RedTint", false);
      if (meta.index == 4) return ModeIndex(ReadIni(L"Enhancement", L"Mode", L"Auto")) != 4;
      return false;
    case ButtonMeta::Role::Danger:
      return ReadBool(L"Diagnostics", L"RedTint", false);
    default:
      return false;
  }
}

Gdiplus::Color GdiPlusColor(COLORREF color, BYTE alpha = 255) {
  return Gdiplus::Color(alpha, GetRValue(color), GetGValue(color),
                        GetBValue(color));
}

void BuildRoundedPath(Gdiplus::GraphicsPath& path, const RECT& rect,
                      int radius) {
  const Gdiplus::REAL x = static_cast<Gdiplus::REAL>(rect.left);
  const Gdiplus::REAL y = static_cast<Gdiplus::REAL>(rect.top);
  const Gdiplus::REAL w = static_cast<Gdiplus::REAL>(rect.right - rect.left);
  const Gdiplus::REAL h = static_cast<Gdiplus::REAL>(rect.bottom - rect.top);
  const int maxDiameter = std::max(
      1, static_cast<int>(std::floor(std::min(w, h))));
  const Gdiplus::REAL d = static_cast<Gdiplus::REAL>(
      std::max(1, std::min(radius, maxDiameter)));
  if (w <= d || h <= d) {
    path.AddRectangle(Gdiplus::RectF(x, y, w, h));
    path.CloseFigure();
    return;
  }
  path.AddArc(x, y, d, d, 180.0f, 90.0f);
  path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
  path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
  path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
}

void FillRounded(HDC dc, const RECT& rect, COLORREF color, int radius) {
  if (!g_gdiplusToken) {
    HBRUSH brush = CreateSolidBrush(color);
    HPEN pen = CreatePen(PS_NULL, 0, color);
    const auto oldBrush = SelectObject(dc, brush);
    const auto oldPen = SelectObject(dc, pen);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
    return;
  }

  Gdiplus::Graphics graphics(dc);
  graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  Gdiplus::GraphicsPath path;
  BuildRoundedPath(path, rect, radius);
  Gdiplus::SolidBrush brush(GdiPlusColor(color));
  graphics.FillPath(&brush, &path);
}

void StrokeRounded(HDC dc, const RECT& rect, COLORREF color, int radius,
                   int width = 1) {
  if (!g_gdiplusToken) {
    HBRUSH brush = static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
    HPEN pen = CreatePen(PS_SOLID, width, color);
    const auto oldBrush = SelectObject(dc, brush);
    const auto oldPen = SelectObject(dc, pen);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    return;
  }

  Gdiplus::Graphics graphics(dc);
  graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  Gdiplus::GraphicsPath path;
  BuildRoundedPath(path, rect, radius);
  Gdiplus::Pen pen(GdiPlusColor(color),
                   static_cast<Gdiplus::REAL>(std::max(1, width)));
  pen.SetAlignment(Gdiplus::PenAlignmentInset);
  graphics.DrawPath(&pen, &path);
}

void DrawEllipseAA(HDC dc, const RECT& rect, COLORREF fillColor,
                   COLORREF strokeColor, int strokeWidth) {
  if (!g_gdiplusToken) {
    HBRUSH brush = CreateSolidBrush(fillColor);
    HPEN pen = CreatePen(PS_SOLID, std::max(1, strokeWidth), strokeColor);
    const auto oldBrush = SelectObject(dc, brush);
    const auto oldPen = SelectObject(dc, pen);
    Ellipse(dc, rect.left, rect.top, rect.right, rect.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
    return;
  }
  Gdiplus::Graphics graphics(dc);
  graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  const Gdiplus::RectF ellipse(
      static_cast<Gdiplus::REAL>(rect.left),
      static_cast<Gdiplus::REAL>(rect.top),
      static_cast<Gdiplus::REAL>(rect.right - rect.left),
      static_cast<Gdiplus::REAL>(rect.bottom - rect.top));
  Gdiplus::SolidBrush brush(GdiPlusColor(fillColor));
  graphics.FillEllipse(&brush, ellipse);
  Gdiplus::Pen pen(GdiPlusColor(strokeColor),
                   static_cast<Gdiplus::REAL>(std::max(1, strokeWidth)));
  pen.SetAlignment(Gdiplus::PenAlignmentInset);
  graphics.DrawEllipse(&pen, ellipse);
}

void DrawOwnerButton(const DRAWITEMSTRUCT& item) {
  auto it = g_buttonMeta.find(item.hwndItem);
  if (it == g_buttonMeta.end()) return;
  const auto& meta = it->second;
  RECT rect = item.rcItem;
  const bool selected = IsButtonSelected(meta);
  const bool pressed = (item.itemState & ODS_SELECTED) != 0;
  const bool disabled = (item.itemState & ODS_DISABLED) != 0;

  // Paint the full child rectangle first. Without this, the untouched corners
  // of a rounded owner-drawn button inherit the default light button brush on
  // some Windows themes/DPI modes.
  FillRect(item.hDC, &rect, BrushFor(kCard));

  COLORREF background = selected ? kCardSelected : kCard;
  if (pressed) background = RGB(38, 43, 60);
  if (meta.role == ButtonMeta::Role::Danger && selected) background = RGB(72, 27, 38);
  FillRounded(item.hDC, rect, background, Ui(12));
  StrokeRounded(item.hDC, rect,
      selected ? (meta.role == ButtonMeta::Role::Danger ? kDanger : kAccent)
               : kBorder, Ui(12), selected ? std::max(1, Ui(2)) : std::max(1, Ui(1)));

  SetBkMode(item.hDC, TRANSPARENT);
  SetTextColor(item.hDC, disabled ? kDim : kText);
  RECT title = rect;
  title.left += Ui(meta.subtitle.empty() ? 12 : 14);
  title.right -= Ui(12);

  // item.rcItem is already in physical pixels because the child control itself
  // was scaled to the system DPI. Decide the layout using its 96-DPI logical
  // height, then scale every internal offset exactly once so title/subtitle
  // spacing remains stable at non-100% Windows display scaling.
  const int physicalHeight = rect.bottom - rect.top;
  const int logicalHeight = MulDiv(physicalHeight, USER_DEFAULT_SCREEN_DPI,
                                   static_cast<int>(g_dpi));
  const bool compact = !meta.subtitle.empty() && logicalHeight <= 56;

  if (meta.subtitle.empty()) {
    title.top = rect.top;
    title.bottom = rect.bottom;
  } else if (compact) {
    title.top = rect.top + Ui(5);
    title.bottom = title.top + Ui(16);
  } else {
    title.top = rect.top + Ui(10);
    title.bottom = title.top + Ui(22);
  }
  SelectObject(item.hDC, meta.subtitle.empty() ? g_fontButton : g_fontBody);
  DrawTextW(item.hDC, meta.title.c_str(), -1, &title,
            DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

  if (!meta.subtitle.empty()) {
    SetTextColor(item.hDC, selected ? RGB(190, 184, 255) : kMuted);
    RECT subtitle = rect;
    subtitle.left += Ui(14);
    subtitle.right -= Ui(12);
    subtitle.top = rect.top + Ui(compact ? 25 : 36);
    subtitle.bottom = rect.bottom - Ui(compact ? 5 : 7);
    SelectObject(item.hDC, g_fontSmall);
    DrawTextW(item.hDC, meta.subtitle.c_str(), -1, &subtitle,
              compact
                  ? (DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS)
                  : (DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS));
  }

  if (selected) {
    RECT dot{rect.right - Ui(24), rect.top + Ui(12), rect.right - Ui(14), rect.top + Ui(22)};
    DrawEllipseAA(item.hDC, dot,
                  meta.role == ButtonMeta::Role::Danger ? kDanger : kAccent2,
                  meta.role == ButtonMeta::Role::Danger ? kDanger : kAccent2,
                  1);
  }
}

LRESULT DrawTrackbar(NMCUSTOMDRAW* draw) {
  if (draw->dwDrawStage == CDDS_PREPAINT) {
    FillRect(draw->hdc, &draw->rc, BrushFor(kCard));
    return CDRF_NOTIFYITEMDRAW;
  }
  if (draw->dwDrawStage != CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;

  HWND slider = draw->hdr.hwndFrom;
  int minValue = 0, maxValue = 100;
  int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
  minValue = static_cast<int>(SendMessageW(slider, TBM_GETRANGEMIN, 0, 0));
  maxValue = static_cast<int>(SendMessageW(slider, TBM_GETRANGEMAX, 0, 0));
  const double t = maxValue == minValue ? 0.0 :
      static_cast<double>(position - minValue) / (maxValue - minValue);

  if (draw->dwItemSpec == TBCD_CHANNEL) {
    RECT rect = draw->rc;
    const int mid = (rect.top + rect.bottom) / 2;
    rect.top = mid - Ui(3);
    rect.bottom = mid + Ui(3);
    FillRounded(draw->hdc, rect, RGB(46, 52, 68), Ui(6));
    RECT fill = rect;
    fill.right = fill.left + static_cast<int>((fill.right - fill.left) * t);
    if (fill.right > fill.left) FillRounded(draw->hdc, fill, kAccent, Ui(6));
    return CDRF_SKIPDEFAULT;
  }
  if (draw->dwItemSpec == TBCD_THUMB) {
    RECT rect = draw->rc;
    InflateRect(&rect, -1, -1);
    DrawEllipseAA(draw->hdc, rect, kAccent2, RGB(215, 247, 255),
                  std::max(1, Ui(2)));
    return CDRF_SKIPDEFAULT;
  }
  return CDRF_DODEFAULT;
}

void DrawCard(HDC dc, RECT rect) {
  FillRounded(dc, rect, kCard, Ui(18));
  StrokeRounded(dc, rect, kBorder, Ui(18), std::max(1, Ui(1)));
}

void DrawTextAt(HDC dc, const wchar_t* text, RECT rect, HFONT font,
                COLORREF color, UINT flags = DT_LEFT | DT_SINGLELINE | DT_VCENTER) {
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  SelectObject(dc, font);
  DrawTextW(dc, text, -1, &rect, flags | DT_NOPREFIX);
}

void DrawHeatmapLegend(HDC dc) {
  RECT label = LayoutRect(356, 276, 478, 300);
  DrawTextAt(dc, L"HEATMAP SCALE", label, g_fontSmall, kMuted);

  struct Stop { COLORREF color; const wchar_t* label; };
  constexpr Stop stops[] = {
      {RGB(8, 10, 18), L"NONE"},
      {RGB(35, 65, 190), L"SUBTLE"},
      {RGB(0, 210, 230), L"LOW"},
      {RGB(55, 205, 105), L"MEDIUM"},
      {RGB(255, 215, 55), L"STRONG"},
      {RGB(255, 60, 45), L"EXTREME"},
  };
  int x = 490;
  for (const auto& stop : stops) {
    RECT swatch = LayoutRect(x, 282, x + 20, 294);
    FillRounded(dc, swatch, stop.color, Ui(5));
    RECT text = LayoutRect(x + 25, 274, x + 92, 302);
    DrawTextAt(dc, stop.label, text, g_fontSmall, kMuted);
    x += 110;
  }
}

void PaintWindow(HWND window) {
  PAINTSTRUCT ps{};
  HDC target = BeginPaint(window, &ps);
  RECT client{};
  GetClientRect(window, &client);
  UpdateResizeScale(window);

  HDC dc = CreateCompatibleDC(target);
  HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
  const auto oldBitmap = SelectObject(dc, bitmap);

  FillRect(dc, &client, BrushFor(kBg));
  RECT header{0, 0, client.right, LayoutY(104)};
  FillRect(dc, &header, BrushFor(kHeader));
  TRIVERTEX vertices[2] = {
      {client.right / 2, 0, 21u << 8, 24u << 8, 31u << 8, 0xFF00},
      {client.right, LayoutY(104), 25u << 8, 34u << 8, 48u << 8, 0xFF00}};
  GRADIENT_RECT gradient{0, 1};
  GradientFill(dc, vertices, 2, &gradient, 1, GRADIENT_FILL_RECT_H);
  RECT accent{0, LayoutY(102), client.right, LayoutY(104)};
  FillRect(dc, &accent, BrushFor(kAccent));

  DrawCard(dc, LayoutRect(20, 124, 320, 818));
  DrawCard(dc, LayoutRect(338, 124, 1196, 314));
  DrawCard(dc, LayoutRect(338, 326, 1196, 626));
  DrawCard(dc, LayoutRect(338, 638, 1196, 818));
  DrawCard(dc, LayoutRect(20, 830, 1196, 906));
  FillRounded(dc, LayoutRect(866, 22, 1174, 64), kPillBackground, Ui(20));
  StrokeRounded(dc, LayoutRect(866, 22, 1174, 64), RGB(55, 116, 99), Ui(20), std::max(1, Ui(1)));
  DrawHeatmapLegend(dc);

  BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
  SelectObject(dc, oldBitmap);
  DeleteObject(bitmap);
  DeleteDC(dc);
  EndPaint(window, &ps);
}

void BuildInterface(HWND window) {
  Put(L"Advanced", L"ConfigPollMs", L"100");
  FlushIni();

  Label(window, L"HereClarity", 30, 14, 340, 40, g_fontTitle, kText,
        SS_LEFT, kHeader);
  Label(window, kAppVersion, 380, 24, 130, 20, g_fontButton, kAccent2,
        SS_LEFT, kHeader);
  Label(window, L"Sharper VR. Fewer artifacts. No re-encode.",
        32, 58, 560, 24, g_fontSubtitle, RGB(198, 210, 228), SS_LEFT, kHeader);
  g_statusPill = Label(window, L"IDLE • NO LIVE SESSION", 874, 24, 292, 38,
                       g_fontButton, kGood, SS_CENTER | SS_CENTERIMAGE,
                       kPillBackground);
  g_applyState = Label(window, L"AUTO-APPLY READY", 950, 72, 210, 18,
                       g_fontSmall, kAccent2, SS_RIGHT, kHeader);

  Label(window, L"SOURCE PRESETS", 42, 144, 240, 25, g_fontHeading, kText);
  g_activePreset = Label(window, L"ACTIVE PRESET  •  CUSTOM", 42, 174,
                          250, 22, g_fontSmall, kAccent2);
  int presetY = 210;
  for (int i = 0; i < static_cast<int>(std::size(kPresets)); ++i) {
    g_presetButtons[i] = OwnerButton(window, 100 + i, kPresets[i].name,
        kPresets[i].subtitle, ButtonMeta::Role::Preset, i,
        38, presetY, 264, 70);
    presetY += 78;
  }
  Label(window,
        L"Start with a preset, then pause on a detailed frame and use 50/50, Difference or Flicker. Fine-tuning applies live — there is no hidden Save button.",
        42, 700, 252, 58, g_fontSmall, kMuted);

  Label(window, L"LIVE PROOF", 360, 144, 180, 25, g_fontHeading, kText);
  Label(window,
        L"Compare the untouched source with the final processed frame. Proof resets when the video changes.",
        360, 171, 500, 34, g_fontSmall, kMuted);
  OwnerButton(window, 215, L"OBVIOUS EFFECT TEST", L"Extreme cleanup proof",
      ButtonMeta::Role::Utility, 0, 868, 142, 148, 50);
  g_redTint = OwnerButton(window, 214, L"RED PATH TEST", L"Routing only",
      ButtonMeta::Role::Danger, 3, 1026, 142, 134, 50);

  g_bypass = OwnerButton(window, 200, L"A/B ENHANCEMENT", L"Ctrl+Shift+E",
      ButtonMeta::Role::Toggle, 4, 360, 220, 150, 52);
  g_proofButtons[0] = OwnerButton(window, 210, L"PROOF OFF", L"Normal output",
      ButtonMeta::Role::Proof, 0, 520, 220, 128, 52);
  g_proofButtons[1] = OwnerButton(window, 211, L"50/50 SPLIT", L"Source | enhanced",
      ButtonMeta::Role::Proof, 1, 658, 220, 146, 52);
  g_proofButtons[2] = OwnerButton(window, 212, L"DIFFERENCE", L"Severity heatmap",
      ButtonMeta::Role::Proof, 2, 814, 220, 146, 52);
  g_proofButtons[3] = OwnerButton(window, 213, L"FLICKER A/B", L"500 ms alternate",
      ButtonMeta::Role::Proof, 3, 970, 220, 170, 52);

  Label(window, L"ARTIFACT CLEANUP", 360, 344, 250, 25,
        g_fontHeading, kText);
  Label(window, L"Remove codec damage before adding clarity. High resolution does not imply high quality.",
        360, 371, 610, 21, g_fontSmall, kMuted);
  g_cleanup = OwnerButton(window, 220, L"CLEANUP ON", L"GPU spatial pass",
      ButtonMeta::Role::Toggle, 1, 1000, 342, 160, 52);

  Label(window, L"DENOISE", 368, 414, 120, 20, g_fontButton, kText);
  Label(window, L"Mosquito noise, grain and shimmer", 368, 436, 300, 18,
        g_fontSmall, kMuted);
  g_denoise = Slider(window, 300, 368, 458, 292, 0, 100, false);

  Label(window, L"DEBAND", 760, 414, 120, 20, g_fontButton, kText);
  Label(window, L"Steps in skies, walls and gradients", 760, 436, 310, 18,
        g_fontSmall, kMuted);
  g_deband = Slider(window, 301, 760, 458, 292, 0, 100, false);

  Label(window, L"DEBLOCK", 368, 512, 120, 20, g_fontButton, kText);
  Label(window, L"Codec squares and macroblock seams", 368, 534, 310, 18,
        g_fontSmall, kMuted);
  g_deblock = Slider(window, 302, 368, 556, 292, 0, 100, false);

  Label(window, L"DERING", 760, 512, 120, 20, g_fontButton, kText);
  Label(window, L"Halos and ripples around strong edges", 760, 534, 320, 18,
        g_fontSmall, kMuted);
  g_dering = Slider(window, 303, 760, 556, 292, 0, 100, false);

  Label(window, L"DETAIL RECOVERY", 360, 656, 220, 25,
        g_fontHeading, kText);
  const wchar_t* modeTitles[] = {L"AUTO", L"RTX VSR", L"FSR 1", L"CAS", L"OFF"};
  const wchar_t* modeSubs[] = {L"Best available", L"NVIDIA AI", L"Upscale", L"Native-size", L"Original"};
  for (int i = 0; i < 5; ++i) {
    g_modeButtons[i] = OwnerButton(window, 230 + i, modeTitles[i], modeSubs[i],
        ButtonMeta::Role::Mode, i, 360 + i * 122, 688, 112, 52);
  }
  g_hdr = OwnerButton(window, 240, L"RTX HDR OFF", L"Experimental",
      ButtonMeta::Role::Toggle, 2, 986, 688, 174, 52);

  Label(window, L"CLARITY / SHARPENING", 368, 754, 210, 18,
        g_fontSmall, kMuted);
  g_clarity = Slider(window, 304, 368, 776, 292, 0, 100, false);
  Label(window, L"UPSCALE FACTOR", 760, 754, 160, 18,
        g_fontSmall, kMuted);
  g_scale = Slider(window, 305, 760, 776, 292, 100, 200, true);

  g_statusBackend = Label(window, L"HereSphere is not connected", 40, 844,
                           560, 22, g_fontHeading, kText);
  g_statusVideo = Label(window, L"Launch HereSphere and play a video to begin", 40, 872, 340, 18,
                         g_fontSmall, kMuted);
  g_statusFrames = Label(window, L"0 processed frames", 390, 872, 210, 18,
                          g_fontSmall, kGood);
  g_statusProof = Label(window, L"Proof: Off", 630, 844, 290, 22,
                         g_fontButton, kAccent2);
  g_statusSettings = Label(window, L"Waiting for a live session", 630, 872,
                            390, 18, g_fontMono, kMuted);
  OwnerButton(window, 250, L"OPEN LOG", L"", ButtonMeta::Role::Utility, 0,
               1040, 842, 130, 28);
  OwnerButton(window, 251, L"OPEN FOLDER", L"", ButtonMeta::Role::Utility, 0,
               1040, 874, 130, 28);

  LoadControls();
  RefreshStatus();
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_CREATE:
      BuildInterface(window);
      LayoutControls(window);
      SetTimer(window, kStatusTimer, 500, nullptr);
      return 0;
    case WM_SIZE:
      if (wParam != SIZE_MINIMIZED) {
        LayoutControls(window);
        InvalidateRect(window, nullptr, FALSE);
      }
      return 0;
    case WM_GETMINMAXINFO: {
      auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
      if (info) {
        info->ptMinTrackSize.x = Ui(kMinWindowWidth);
        info->ptMinTrackSize.y = Ui(kMinWindowHeight);
      }
      return 0;
    }
    case WM_PAINT:
      PaintWindow(window);
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_CTLCOLORSTATIC: {
      HDC dc = reinterpret_cast<HDC>(wParam);
      HWND control = reinterpret_cast<HWND>(lParam);
      const auto it = g_labelStyles.find(control);
      const LabelStyle style = it == g_labelStyles.end()
          ? LabelStyle{} : it->second;
      SetBkMode(dc, OPAQUE);
      SetBkColor(dc, style.background);
      SetTextColor(dc, style.foreground);
      return reinterpret_cast<LRESULT>(BrushFor(style.background));
    }
    case WM_DRAWITEM:
      DrawOwnerButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam));
      return TRUE;
    case WM_NOTIFY: {
      auto* header = reinterpret_cast<NMHDR*>(lParam);
      if (header && header->code == NM_CUSTOMDRAW) {
        return DrawTrackbar(reinterpret_cast<NMCUSTOMDRAW*>(lParam));
      }
      break;
    }
    case WM_HSCROLL:
      RefreshSliderLabels();
      ScheduleApply(true);
      return 0;
    case WM_COMMAND: {
      const int id = LOWORD(wParam);
      if (id >= 100 && id < 106) {
        ApplyPreset(kPresets[id - 100]);
      } else if (id == 200) {
        const auto mode = ReadIni(L"Enhancement", L"Mode", L"Auto");
        if (ModeIndex(mode) == 4) {
          auto previous = ReadIni(L"Enhancement", L"LastMode", L"Auto");
          if (_wcsicmp(previous.c_str(), L"Off") == 0) previous = L"Auto";
          Put(L"Enhancement", L"Mode", previous);
        } else {
          Put(L"Enhancement", L"LastMode", mode);
          Put(L"Enhancement", L"Mode", L"Off");
        }
        FlushIni();
        LoadControls();
      } else if (id >= 210 && id <= 213) {
        SetProof(id - 210);
      } else if (id == 214) {
        ToggleIniBool(L"Diagnostics", L"RedTint", false);
        Put(L"Diagnostics", L"ProofMode", L"Off");
        FlushIni();
        InvalidateControls();
      } else if (id == 215) {
        ApplyExtremeProof();
      } else if (id == 220) {
        ToggleIniBool(L"Enhancement", L"Cleanup", true, true);
      } else if (id >= 230 && id <= 234) {
        SetMode(id - 230);
      } else if (id == 240) {
        const bool enabled = ReadBool(L"RTXVideo", L"HDR", false);
        if (!enabled && !ReadBool(L"RTXVideo", L"HDRExperimentalAcknowledged", false)) {
          const int answer = MessageBoxW(window,
              L"RTX Video HDR output through SteamVR/HMD remains experimental. Enable it anyway?",
              L"HereClarity — Experimental HDR", MB_YESNO | MB_ICONWARNING);
          if (answer != IDYES) break;
          Put(L"RTXVideo", L"HDRExperimentalAcknowledged", L"1");
        }
        ToggleIniBool(L"RTXVideo", L"HDR", false);
      } else if (id == 250) {
        ShellExecuteW(window, L"open", (Root() / L"HereClarity.log").c_str(),
                      nullptr, nullptr, SW_SHOWNORMAL);
      } else if (id == 251) {
        ShellExecuteW(window, L"open", Root().c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
      }
      InvalidateControls();
      return 0;
    }
    case WM_TIMER:
      if (wParam == kStatusTimer) {
        RefreshStatus();
      } else if (wParam == kApplyTimer) {
        KillTimer(window, kApplyTimer);
        ApplyControls(g_sourceDirty);
        g_sourceDirty = false;
      }
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      return DefWindowProcW(window, message, wParam, lParam);
  }
  return DefWindowProcW(window, message, wParam, lParam);
}

void DeleteFonts() {
  for (HFONT font : {g_fontTitle, g_fontSubtitle, g_fontHeading, g_fontBody,
                     g_fontSmall, g_fontButton, g_fontMono}) {
    if (font) DeleteObject(font);
  }
  if (g_backgroundBrush) DeleteObject(g_backgroundBrush);
  for (auto& [_, brush] : g_brushCache) {
    if (brush) DeleteObject(brush);
  }
  g_brushCache.clear();
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR commandLine, int show) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
  g_dpi = GetDpiForSystem();

  // Single-instance control panel. This closes the race between Ctrl+Shift+C
  // detecting no window and a second process creating one.
  HANDLE singleton = CreateMutexW(nullptr, TRUE, kConfigMutexName);
  if (singleton && GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(singleton);
    for (int attempt = 0; attempt < 30; ++attempt) {
      if (FocusExistingWindow()) return 0;
      Sleep(50);
    }
    return 0;
  }
  if (FocusExistingWindow()) {
    if (singleton) CloseHandle(singleton);
    return 0;
  }

  const bool overlayMode = commandLine && wcsstr(commandLine, L"--overlay") != nullptr;

  Gdiplus::GdiplusStartupInput gdiplusInput;
  if (Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusInput, nullptr) !=
      Gdiplus::Ok) {
    g_gdiplusToken = 0;
  }

  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
  InitCommonControlsEx(&controls);

  g_fontTitle = MakeFont(29, FW_BOLD);
  g_fontSubtitle = MakeFont(11, FW_NORMAL);
  g_fontHeading = MakeFont(13, FW_BOLD);
  g_fontBody = MakeFont(10, FW_SEMIBOLD);
  g_fontSmall = MakeFont(9, FW_NORMAL);
  g_fontButton = MakeFont(10, FW_BOLD);
  g_fontMono = MakeFont(9, FW_NORMAL, L"Cascadia Mono");
  g_backgroundBrush = CreateSolidBrush(kBg);

  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = WindowProc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  wc.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(101));
  wc.hbrBackground = g_backgroundBrush;
  wc.lpszClassName = kWindowClassName;
  RegisterClassExW(&wc);

  RECT desired{0, 0, Ui(kWindowWidth), Ui(kWindowHeight)};
  AdjustWindowRectExForDpi(&desired, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                                   WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME,
                           FALSE, overlayMode ? WS_EX_TOPMOST : 0, g_dpi);
  g_window = CreateWindowExW(
      overlayMode ? WS_EX_TOPMOST : 0, wc.lpszClassName,
      L"HereClarity 0.5.0-alpha — Video Enhancement",
      WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX |
      WS_MAXIMIZEBOX | WS_THICKFRAME | WS_CLIPCHILDREN,
      CW_USEDEFAULT, CW_USEDEFAULT, desired.right - desired.left,
      desired.bottom - desired.top, nullptr, nullptr, instance, nullptr);

  BOOL dark = TRUE;
  constexpr DWORD kImmersiveDarkMode = 20;
  DwmSetWindowAttribute(g_window, kImmersiveDarkMode, &dark, sizeof(dark));
  ShowWindow(g_window, show);
  UpdateWindow(g_window);

  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  DeleteFonts();
  if (g_gdiplusToken) {
    Gdiplus::GdiplusShutdown(g_gdiplusToken);
    g_gdiplusToken = 0;
  }
  if (singleton) CloseHandle(singleton);
  return static_cast<int>(message.wParam);
}

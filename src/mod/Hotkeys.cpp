#include "Hotkeys.h"
#include "Log.h"
#include <shellapi.h>

namespace hclr {
namespace {
bool Pressed(int vk) {
  return (GetAsyncKeyState(vk) & 1) != 0;
}

std::wstring ReadMode(const std::filesystem::path& path) {
  wchar_t current[64]{};
  GetPrivateProfileStringW(L"Enhancement", L"Mode", L"Auto", current,
                           static_cast<DWORD>(std::size(current)), path.c_str());
  return current;
}

void Feedback(bool enabled) {
  MessageBeep(enabled ? MB_OK : MB_ICONHAND);
}

void ToggleEnhancement(const std::filesystem::path& path) {
  const auto current = ReadMode(path);
  const bool isOff = _wcsicmp(current.c_str(), L"Off") == 0;
  if (isOff) {
    wchar_t previous[64]{};
    GetPrivateProfileStringW(L"Enhancement", L"LastMode", L"Auto", previous,
                             static_cast<DWORD>(std::size(previous)), path.c_str());
    if (_wcsicmp(previous, L"Off") == 0 || previous[0] == L'\0') {
      wcscpy_s(previous, L"Auto");
    }
    WritePrivateProfileStringW(L"Enhancement", L"Mode", previous, path.c_str());
    LogInfo(L"hotkey toggled detail enhancement on ({})", previous);
  } else {
    WritePrivateProfileStringW(L"Enhancement", L"LastMode", current.c_str(), path.c_str());
    WritePrivateProfileStringW(L"Enhancement", L"Mode", L"Off", path.c_str());
    LogInfo(L"hotkey toggled detail enhancement off");
  }
  Feedback(isOff);
}

void CycleEnhancement(const std::filesystem::path& path) {
  const auto current = ReadMode(path);
  const wchar_t* next = L"Auto";
  if (_wcsicmp(current.c_str(), L"Auto") == 0) next = L"RTX";
  else if (_wcsicmp(current.c_str(), L"RTX") == 0 || _wcsicmp(current.c_str(), L"RTX VSR") == 0) next = L"FSR1";
  else if (_wcsicmp(current.c_str(), L"FSR1") == 0 || _wcsicmp(current.c_str(), L"FSR") == 0) next = L"CAS";
  else if (_wcsicmp(current.c_str(), L"CAS") == 0) next = L"Off";
  WritePrivateProfileStringW(L"Enhancement", L"Preset", L"Custom", path.c_str());
  WritePrivateProfileStringW(L"Enhancement", L"Mode", next, path.c_str());
  LogInfo(L"hotkey cycled detail mode to {} (preset now Custom)", next);
  Feedback(_wcsicmp(next, L"Off") != 0);
}

void ToggleDebugRedTint(const std::filesystem::path& path) {
  wchar_t value[16]{};
  GetPrivateProfileStringW(L"Diagnostics", L"RedTint", L"0", value,
                           static_cast<DWORD>(std::size(value)), path.c_str());
  const bool enabled = wcstol(value, nullptr, 10) != 0;
  WritePrivateProfileStringW(L"Diagnostics", L"RedTint",
                             enabled ? L"0" : L"1", path.c_str());
  LogInfo(L"hotkey toggled diagnostic red tint {}", enabled ? L"off" : L"on");
  Feedback(!enabled);
}


void CycleProofMode(const std::filesystem::path& path) {
  wchar_t value[64]{};
  GetPrivateProfileStringW(L"Diagnostics", L"ProofMode", L"Off", value,
                           static_cast<DWORD>(std::size(value)), path.c_str());
  const wchar_t* next = L"Split";
  if (_wcsicmp(value, L"Split") == 0) next = L"Difference";
  else if (_wcsicmp(value, L"Difference") == 0) next = L"Flicker";
  else if (_wcsicmp(value, L"Flicker") == 0) next = L"Off";
  if (_wcsicmp(next, L"Off") != 0 &&
      _wcsicmp(ReadMode(path).c_str(), L"Off") == 0) {
    wchar_t previous[64]{};
    GetPrivateProfileStringW(L"Enhancement", L"LastMode", L"Auto", previous,
                             static_cast<DWORD>(std::size(previous)), path.c_str());
    if (_wcsicmp(previous, L"Off") == 0 || previous[0] == L'\0') {
      wcscpy_s(previous, L"Auto");
    }
    WritePrivateProfileStringW(L"Enhancement", L"Mode", previous, path.c_str());
  }
  WritePrivateProfileStringW(L"Diagnostics", L"RedTint", L"0", path.c_str());
  WritePrivateProfileStringW(L"Diagnostics", L"ProofMode", next, path.c_str());
  LogInfo(L"hotkey cycled visual proof mode to {}", next);
  Feedback(_wcsicmp(next, L"Off") != 0);
}

bool FocusExistingControlPanel() {
  constexpr wchar_t kConfigWindowClass[] = L"HereClarityConfigModern";
  HWND window = FindWindowW(kConfigWindowClass, nullptr);
  if (!window) return false;

  if (IsIconic(window)) {
    ShowWindow(window, SW_RESTORE);
  } else {
    ShowWindow(window, SW_SHOW);
  }
  BringWindowToTop(window);
  SetForegroundWindow(window);
  SetActiveWindow(window);
  LogInfo(L"brought existing HereClarity control panel to front");
  return true;
}

void OpenControlPanel(const std::filesystem::path& ini) {
  if (FocusExistingControlPanel()) return;

  const auto exe = ini.parent_path() / L"HereClarityConfig.exe";
  const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(
      nullptr, L"open", exe.c_str(), L"--overlay", ini.parent_path().c_str(), SW_SHOWNORMAL));
  if (result <= 32) LogWarn(L"unable to open HereClarityConfig.exe ({})", result);
  else LogInfo(L"opened HereClarity control panel");
}

void ToggleHdr(const std::filesystem::path& path) {
  wchar_t value[16]{};
  GetPrivateProfileStringW(L"RTXVideo", L"HDR", L"0", value,
                           static_cast<DWORD>(std::size(value)), path.c_str());
  const bool enabled = wcstol(value, nullptr, 10) != 0;
  WritePrivateProfileStringW(L"RTXVideo", L"HDR",
                             enabled ? L"0" : L"1", path.c_str());
  LogInfo(L"hotkey toggled experimental HDR {}", enabled ? L"off" : L"on");
  Feedback(!enabled);
}
}  // namespace

bool ProcessHotkeys(const std::filesystem::path& ini) {
  if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) == 0 ||
      (GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0) {
    return false;
  }
  bool changed = false;
  if (Pressed('E')) { ToggleEnhancement(ini); changed = true; }
  if (Pressed('V')) { CycleEnhancement(ini); changed = true; }
  if (Pressed('H')) { ToggleHdr(ini); changed = true; }
  if (Pressed('C')) OpenControlPanel(ini);
  if (Pressed('T')) { ToggleDebugRedTint(ini); changed = true; }
  if (Pressed('P')) { CycleProofMode(ini); changed = true; }
  return changed;
}
}  // namespace hclr

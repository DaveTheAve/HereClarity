#include "Mod.h"
#include <windows.h>

// We need XInput's public structures/constants, but this DLL *implements* the
// XInput exports. The Windows SDK header normally declares those functions as
// imported APIs; defining functions with the same names in this translation
// unit then causes MSVC C2375 (different linkage). Rename only the header-side
// declarations while including xinput.h, then restore the public names for our
// proxy exports below.
#define XInputGetState HCLR_XInputGetState_HeaderDeclaration
#define XInputSetState HCLR_XInputSetState_HeaderDeclaration
#define XInputGetCapabilities HCLR_XInputGetCapabilities_HeaderDeclaration
#define XInputEnable HCLR_XInputEnable_HeaderDeclaration
#define XInputGetDSoundAudioDeviceGuids HCLR_XInputGetDSoundAudioDeviceGuids_HeaderDeclaration
#define XInputGetBatteryInformation HCLR_XInputGetBatteryInformation_HeaderDeclaration
#define XInputGetKeystroke HCLR_XInputGetKeystroke_HeaderDeclaration
#include <xinput.h>
#undef XInputGetState
#undef XInputSetState
#undef XInputGetCapabilities
#undef XInputEnable
#undef XInputGetDSoundAudioDeviceGuids
#undef XInputGetBatteryInformation
#undef XInputGetKeystroke

#include <mutex>
#include <filesystem>

namespace {
HMODULE realDll{};std::once_flag once;
void LoadReal(){
  // Preserve another application-local XInput proxy when the installer backed
  // one up. This makes HereClarity a polite first loader instead of silently
  // disabling an existing controller/mod wrapper.
  auto chained=hclr::Mod::Instance().Root()/L"HereClarity.backup"/L"xinput1_3.dll";
  if(std::filesystem::exists(chained)) realDll=LoadLibraryW(chained.c_str());
  if(!realDll){wchar_t sys[MAX_PATH]{};GetSystemDirectoryW(sys,MAX_PATH);auto p=std::filesystem::path(sys)/L"xinput1_3.dll";realDll=LoadLibraryW(p.c_str());}
}
template<class T>T Proc(const char* name){std::call_once(once,LoadReal);return realDll?reinterpret_cast<T>(GetProcAddress(realDll,name)):nullptr;}
template<class T>T Ord(WORD n){std::call_once(once,LoadReal);return realDll?reinterpret_cast<T>(GetProcAddress(realDll,MAKEINTRESOURCEA(n))):nullptr;}
}
extern "C" __declspec(dllexport) DWORD WINAPI XInputGetState(DWORD u,XINPUT_STATE* s){using F=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);auto f=Proc<F>("XInputGetState");return f?f(u,s):ERROR_DEVICE_NOT_CONNECTED;}
extern "C" __declspec(dllexport) DWORD WINAPI XInputSetState(DWORD u,XINPUT_VIBRATION* v){using F=DWORD(WINAPI*)(DWORD,XINPUT_VIBRATION*);auto f=Proc<F>("XInputSetState");return f?f(u,v):ERROR_DEVICE_NOT_CONNECTED;}
extern "C" __declspec(dllexport) DWORD WINAPI XInputGetCapabilities(DWORD u,DWORD fl,XINPUT_CAPABILITIES* c){using F=DWORD(WINAPI*)(DWORD,DWORD,XINPUT_CAPABILITIES*);auto f=Proc<F>("XInputGetCapabilities");return f?f(u,fl,c):ERROR_DEVICE_NOT_CONNECTED;}
extern "C" __declspec(dllexport) void WINAPI XInputEnable(BOOL e){using F=void(WINAPI*)(BOOL);if(auto f=Proc<F>("XInputEnable"))f(e);}
extern "C" __declspec(dllexport) DWORD WINAPI XInputGetDSoundAudioDeviceGuids(DWORD u,GUID* r,GUID* c){using F=DWORD(WINAPI*)(DWORD,GUID*,GUID*);auto f=Proc<F>("XInputGetDSoundAudioDeviceGuids");return f?f(u,r,c):ERROR_DEVICE_NOT_CONNECTED;}
extern "C" __declspec(dllexport) DWORD WINAPI XInputGetBatteryInformation(DWORD u,BYTE d,XINPUT_BATTERY_INFORMATION* b){using F=DWORD(WINAPI*)(DWORD,BYTE,XINPUT_BATTERY_INFORMATION*);auto f=Proc<F>("XInputGetBatteryInformation");return f?f(u,d,b):ERROR_DEVICE_NOT_CONNECTED;}
extern "C" __declspec(dllexport) DWORD WINAPI XInputGetKeystroke(DWORD u,DWORD r,XINPUT_KEYSTROKE* k){using F=DWORD(WINAPI*)(DWORD,DWORD,XINPUT_KEYSTROKE*);auto f=Proc<F>("XInputGetKeystroke");return f?f(u,r,k):ERROR_DEVICE_NOT_CONNECTED;}
extern "C" __declspec(dllexport) DWORD WINAPI XInputGetStateEx(DWORD u,void* s){using F=DWORD(WINAPI*)(DWORD,void*);auto f=Ord<F>(100);return f?f(u,s):ERROR_DEVICE_NOT_CONNECTED;}
BOOL WINAPI DllMain(HINSTANCE h,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){DisableThreadLibraryCalls(h);hclr::Mod::Instance().EarlyAttach(h);}return TRUE;}

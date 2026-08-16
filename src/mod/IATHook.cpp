#include "IATHook.h"
#include <cstring>

namespace hclr {
bool ReplaceImport(HMODULE image, const char* dllName, const char* functionName,
                   void* replacement, void** original) {
  if(!image) return false;
  auto base=reinterpret_cast<std::uint8_t*>(image);
  auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
  if(dos->e_magic!=IMAGE_DOS_SIGNATURE) return false;
  auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
  auto& dir=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if(!dir.VirtualAddress) return false;
  auto desc=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+dir.VirtualAddress);
  for(;desc->Name;++desc) {
    auto name=reinterpret_cast<const char*>(base+desc->Name);
    if(_stricmp(name,dllName)!=0) continue;
    auto thunk=reinterpret_cast<IMAGE_THUNK_DATA64*>(base+desc->FirstThunk);
    auto origThunk=desc->OriginalFirstThunk ? reinterpret_cast<IMAGE_THUNK_DATA64*>(base+desc->OriginalFirstThunk) : thunk;
    for(;origThunk->u1.AddressOfData;++origThunk,++thunk) {
      if(IMAGE_SNAP_BY_ORDINAL64(origThunk->u1.Ordinal)) continue;
      auto ibn=reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+origThunk->u1.AddressOfData);
      if(strcmp(reinterpret_cast<const char*>(ibn->Name),functionName)!=0) continue;
      DWORD old{}; if(!VirtualProtect(&thunk->u1.Function,sizeof(ULONGLONG),PAGE_READWRITE,&old)) return false;
      if(original) *original=reinterpret_cast<void*>(thunk->u1.Function);
      thunk->u1.Function=reinterpret_cast<ULONGLONG>(replacement);
      DWORD ignored{}; VirtualProtect(&thunk->u1.Function,sizeof(ULONGLONG),old,&ignored);
      FlushInstructionCache(GetCurrentProcess(),&thunk->u1.Function,sizeof(ULONGLONG));
      return true;
    }
  }
  return false;
}
}

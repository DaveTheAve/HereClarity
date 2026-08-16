#pragma once
#include "Common.h"
namespace hclr {
bool ReplaceImport(HMODULE image, const char* dllName, const char* functionName,
                   void* replacement, void** original);
}

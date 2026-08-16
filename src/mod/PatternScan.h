#pragma once
#include "Common.h"
namespace hclr {
struct BytePattern { std::vector<int> bytes; };
std::optional<BytePattern> ParsePattern(const std::wstring& text);
void* FindPatternInTextSection(HMODULE module, const BytePattern& pattern);
}

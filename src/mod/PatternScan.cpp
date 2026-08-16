#include "PatternScan.h"
#include <sstream>

namespace hclr {
std::optional<BytePattern> ParsePattern(const std::wstring& text) {
  BytePattern p; std::wistringstream ss(text); std::wstring token;
  while (ss >> token) {
    if (token == L"??" || token == L"?") p.bytes.push_back(-1);
    else {
      try { p.bytes.push_back(std::stoi(token, nullptr, 16) & 0xff); }
      catch (...) { return std::nullopt; }
    }
  }
  return p.bytes.empty() ? std::nullopt : std::optional<BytePattern>(std::move(p));
}

void* FindPatternInTextSection(HMODULE module, const BytePattern& pattern) {
  if (!module || pattern.bytes.empty()) return nullptr;
  auto base = reinterpret_cast<std::uint8_t*>(module);
  auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
  auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
  auto section = IMAGE_FIRST_SECTION(nt);
  for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
    char name[9]{}; memcpy(name, section->Name, 8);
    if (strcmp(name, ".text") != 0) continue;
    auto start = base + section->VirtualAddress;
    const size_t size = section->Misc.VirtualSize;
    if (size < pattern.bytes.size()) return nullptr;
    for (size_t pos = 0; pos <= size - pattern.bytes.size(); ++pos) {
      bool match = true;
      for (size_t j = 0; j < pattern.bytes.size(); ++j) {
        if (pattern.bytes[j] >= 0 && start[pos + j] != static_cast<std::uint8_t>(pattern.bytes[j])) { match = false; break; }
      }
      if (match) return start + pos;
    }
  }
  return nullptr;
}
}

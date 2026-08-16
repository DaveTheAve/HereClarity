#pragma once
#include "Common.h"
#include <format>

namespace hclr {
void InitLog(const std::filesystem::path& path);
void LogLine(const wchar_t* level, const std::wstring& text);
template<class... Args>
void LogInfo(std::wformat_string<Args...> fmt, Args&&... args) {
  LogLine(L"INFO", std::format(fmt, std::forward<Args>(args)...));
}
template<class... Args>
void LogWarn(std::wformat_string<Args...> fmt, Args&&... args) {
  LogLine(L"WARN", std::format(fmt, std::forward<Args>(args)...));
}
template<class... Args>
void LogError(std::wformat_string<Args...> fmt, Args&&... args) {
  LogLine(L"ERROR", std::format(fmt, std::forward<Args>(args)...));
}
}

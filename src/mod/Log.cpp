#include "Log.h"
#include <fstream>
#include <iomanip>

namespace hclr {
namespace { std::mutex g_mutex; std::filesystem::path g_path; }
void InitLog(const std::filesystem::path& path) { std::lock_guard lock(g_mutex); g_path = path; }
void LogLine(const wchar_t* level, const std::wstring& text) {
  std::lock_guard lock(g_mutex);
  if (g_path.empty()) return;
  std::wofstream out(g_path, std::ios::app);
  if (!out) return;
  const auto now = std::chrono::system_clock::now();
  const auto t = std::chrono::system_clock::to_time_t(now);
  tm local{}; localtime_s(&local, &t);
  out << std::put_time(&local, L"%Y-%m-%d %H:%M:%S") << L" [" << level << L"] " << text << L"\n";
}
}

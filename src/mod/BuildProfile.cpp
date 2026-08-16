#include "BuildProfile.h"

#include <fstream>
#include <map>

namespace hclr {
namespace {
std::wstring Trim(std::wstring s) {
  auto isspacew = [](wchar_t c) { return iswspace(c) != 0; };
  while (!s.empty() && isspacew(s.front())) s.erase(s.begin());
  while (!s.empty() && isspacew(s.back())) s.pop_back();
  return s;
}

bool LoadTarget(const std::map<std::wstring, std::wstring>& kv,
                const wchar_t* section, SignatureTarget& target) {
  const std::wstring prefix = std::wstring(section) + L".";
  auto patternIt = kv.find(prefix + L"Pattern");
  if (patternIt == kv.end()) return false;
  auto parsed = ParsePattern(patternIt->second);
  if (!parsed) return false;
  target.pattern = *parsed;

  auto offsetIt = kv.find(prefix + L"Offset");
  if (offsetIt != kv.end()) {
    try {
      target.offset = std::stoll(offsetIt->second);
    } catch (...) {
      target.offset = 0;
    }
  }
  return true;
}

std::optional<BuildProfile> LoadOne(const std::filesystem::path& path) {
  std::wifstream in(path);
  if (!in) return std::nullopt;

  std::wstring section;
  std::wstring line;
  std::map<std::wstring, std::wstring> kv;
  while (std::getline(in, line)) {
    line = Trim(line);
    if (line.empty() || line[0] == L'#' || line[0] == L';') continue;
    if (line.front() == L'[' && line.back() == L']') {
      section = line.substr(1, line.size() - 2);
      continue;
    }
    const auto eq = line.find(L'=');
    if (eq == std::wstring::npos) continue;
    kv[section + L"." + Trim(line.substr(0, eq))] =
        Trim(line.substr(eq + 1));
  }

  BuildProfile build;
  build.sourcePath = path;
  build.name = kv[L"Build.Name"];
  build.sha256 = kv[L"Build.SHA256"];
  try {
    build.fileSize = std::stoull(kv[L"Build.FileSize"]);
  } catch (...) {
    return std::nullopt;
  }

  if (!LoadTarget(kv, L"MediaTextureRender", build.mediaTextureRender) ||
      !LoadTarget(kv, L"ConvertMedia", build.convertMedia) ||
      !LoadTarget(kv, L"AlternateConvert", build.alternateConvert) ||
      !LoadTarget(kv, L"ExternalConvert", build.externalConvert) ||
      !LoadTarget(kv, L"ConvertCore", build.convertCore)) {
    return std::nullopt;
  }
  return build;
}
}  // namespace

std::optional<BuildProfile> FindBuildProfile(
    const std::filesystem::path& dir, const std::wstring& sha,
    std::uint64_t size) {
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec)) return std::nullopt;
  for (auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec) break;
    if (!entry.is_regular_file() || entry.path().extension() != L".sig") {
      continue;
    }
    auto build = LoadOne(entry.path());
    if (build && _wcsicmp(build->sha256.c_str(), sha.c_str()) == 0 &&
        build->fileSize == size) {
      return build;
    }
  }
  return std::nullopt;
}

}  // namespace hclr

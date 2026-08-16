#pragma once
#include "Common.h"
#include "PatternScan.h"

namespace hclr {

struct SignatureTarget {
  BytePattern pattern;
  std::ptrdiff_t offset = 0;
};

struct BuildProfile {
  std::wstring name;
  std::wstring sha256;
  std::uint64_t fileSize = 0;

  // Broad UE media-resource render function. Useful as a compatibility
  // anchor, but too broad to be the only resource-identification boundary.
  SignatureTarget mediaTextureRender;

  // Narrow conversion functions from the current HereSphere build. Resources
  // touched inside these scopes are treated as strong media candidates.
  SignatureTarget convertMedia;
  SignatureTarget alternateConvert;
  SignatureTarget externalConvert;
  SignatureTarget convertCore;

  std::filesystem::path sourcePath;
};

std::optional<BuildProfile> FindBuildProfile(
    const std::filesystem::path& signaturesDir,
    const std::wstring& exeSha256,
    std::uint64_t exeSize);

}  // namespace hclr

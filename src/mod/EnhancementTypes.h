#pragma once
#include "Common.h"

namespace hclr {

struct EnhanceResult {
  ComPtr<ID3D11ShaderResourceView> view;
  bool cleanupApplied = false;
  bool fsrApplied = false;
  bool casApplied = false;
  bool vsrApplied = false;
  bool hdrApplied = false;
  bool debugTintApplied = false;
  bool proofApplied = false;
  unsigned outputWidth = 0;
  unsigned outputHeight = 0;
  std::wstring backend;
  std::wstring detail;
};

}  // namespace hclr

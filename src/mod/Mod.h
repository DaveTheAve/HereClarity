#pragma once
#include "Common.h"
namespace hclr { class Mod { public: static Mod& Instance(); void EarlyAttach(HMODULE proxy); void OnD3D11Ready(ID3D11Device* device,ID3D11DeviceContext* context); const std::filesystem::path& Root() const{return root_;} private: std::filesystem::path root_; HMODULE proxy_{}; std::once_flag runtimeOnce_; }; }

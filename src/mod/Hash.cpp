#include "Hash.h"
#include <bcrypt.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#pragma comment(lib, "bcrypt.lib")

namespace hclr {
std::wstring Sha256File(const std::filesystem::path& path) {
  BCRYPT_ALG_HANDLE alg{}; BCRYPT_HASH_HANDLE hash{};
  DWORD objLen{}, cb{}, hashLen{};
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return L"";
  BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
  BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cb, 0);
  std::vector<UCHAR> obj(objLen), digest(hashLen);
  if (BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) < 0) { BCryptCloseAlgorithmProvider(alg,0); return L""; }
  std::ifstream in(path, std::ios::binary);
  std::vector<char> buf(1024 * 1024);
  while (in) { in.read(buf.data(), buf.size()); auto n = in.gcount(); if (n > 0) BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(n), 0); }
  BCryptFinishHash(hash, digest.data(), hashLen, 0);
  BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg, 0);
  std::wostringstream out; out << std::hex << std::setfill(L'0');
  for (auto b : digest) out << std::setw(2) << static_cast<unsigned>(b);
  return out.str();
}
}

#pragma once
#include <cstddef>
#include <cstdint>
// not a real HMAC: the frames only have to match between the two ends of this test
#define MBEDTLS_MD_SHA256 6
inline const void* mbedtls_md_info_from_type(int) { return nullptr; }
inline int mbedtls_md_hmac(const void*, const uint8_t* k, size_t kn, const uint8_t* m, size_t n, uint8_t* out) {
  uint64_t v = 1469598103934665603ULL;
  for (size_t i = 0; i < kn; i++) v = (v ^ k[i]) * 1099511628211ULL;
  for (size_t i = 0; i < n; i++) v = (v ^ m[i]) * 1099511628211ULL;
  for (int i = 0; i < 32; i++) { v = (v ^ (uint64_t)i) * 1099511628211ULL; out[i] = (uint8_t)(v >> 56); }
  return 0;
}

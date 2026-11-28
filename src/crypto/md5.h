#pragma once

#include <cstdint>
#include <cstddef>
#include <string>

namespace fsc::crypto {

struct Md5 {
  uint32_t state[4] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
  uint64_t length = 0;
  uint8_t buffer[64] = {};
  size_t buffered = 0;

  void update(const void* data, size_t size);
  void final(uint8_t digest[16]);
};

std::string md5_hex(const void* data, size_t size);

}  // namespace fsc::crypto

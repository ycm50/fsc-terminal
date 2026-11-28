// Bit exact clone of java.util.Random (48 bit LCG + Java's signed arithmetic).
#pragma once

#include <cstdint>
#include <cstddef>

namespace fsc::crypto {

class JavaRandom {
 public:
  explicit JavaRandom(int64_t seed = 0);

  static JavaRandom from_entropy();

  int32_t next_int();               // next(32)
  int32_t next_int(int32_t bound);  // Java's bound semantics
  int64_t next_long();
  void next_bytes(uint8_t* data, size_t length);

 private:
  int32_t next_bits(int bits);
  uint64_t seed_;
};

}  // namespace fsc::crypto

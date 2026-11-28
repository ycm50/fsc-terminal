#include "crypto/jrandom.h"

#include <random>

namespace fsc::crypto {
namespace {

constexpr uint64_t kMultiplier = 0x5DEECE66DULL;
constexpr uint64_t kAddend = 0xBULL;
constexpr uint64_t kMask = (1ULL << 48) - 1;

}  // namespace

JavaRandom::JavaRandom(int64_t seed)
    : seed_((static_cast<uint64_t>(seed) ^ kMultiplier) & kMask) {}

JavaRandom JavaRandom::from_entropy() {
  std::random_device device;
  const uint64_t high = static_cast<uint64_t>(device()) << 32;
  const uint64_t low = device();
  return JavaRandom(static_cast<int64_t>(high | low));
}

int32_t JavaRandom::next_bits(int bits) {
  seed_ = (seed_ * kMultiplier + kAddend) & kMask;
  return static_cast<int32_t>(static_cast<uint32_t>(seed_ >> (48 - bits)) &
                              (bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u)));
}

int32_t JavaRandom::next_int() { return next_bits(32); }

int32_t JavaRandom::next_int(int32_t bound) {
  if (bound <= 0) return 0;
  int32_t value = next_bits(31);
  const int32_t m = bound - 1;
  if ((bound & m) == 0) {  // power of two
    return static_cast<int32_t>((static_cast<int64_t>(bound) * value) >> 31);
  }
  // Java's rejection loop; the arithmetic is 32 bit wrapping, so compute it
  // unsigned to avoid signed overflow.
  int32_t result = value % bound;
  while (static_cast<int32_t>(static_cast<uint32_t>(value) - static_cast<uint32_t>(result) +
                              static_cast<uint32_t>(m)) < 0) {
    value = next_bits(31);
    result = value % bound;
  }
  return result;
}

int64_t JavaRandom::next_long() {
  const int64_t high = next_bits(32);
  const int64_t low = next_bits(32);
  return static_cast<int64_t>((static_cast<uint64_t>(high) << 32) + static_cast<uint64_t>(low));
}

void JavaRandom::next_bytes(uint8_t* data, size_t length) {
  size_t index = 0;
  while (index < length) {
    int32_t chunk = next_int();
    for (int i = 0; i < 4 && index < length; ++i, ++index) {
      data[index] = static_cast<uint8_t>(chunk & 0xFF);
      chunk >>= 8;
    }
  }
}

}  // namespace fsc::crypto

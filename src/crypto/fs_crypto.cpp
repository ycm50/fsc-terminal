#include "crypto/fs_crypto.h"

#include <cstdint>
#include <vector>

#include "crypto/base64.h"
#include "crypto/des.h"
#include "crypto/jrandom.h"
#include "crypto/md5.h"

namespace fsc::crypto {
namespace {

constexpr int64_t kDividend = 3680984568597093857LL;

inline int64_t signed_byte(unsigned char value) {
  return value >= 128 ? static_cast<int64_t>(value) - 256 : static_cast<int64_t>(value);
}

void write_be64(uint8_t* out, int64_t value) {
  const uint64_t raw = static_cast<uint64_t>(value);
  for (int i = 0; i < 8; ++i) out[i] = static_cast<uint8_t>((raw >> (56 - 8 * i)) & 0xFF);
}

}  // namespace

void derive_key(const unsigned char head[8], unsigned char key[8]) {
  int32_t divisor = JavaRandom(signed_byte(head[5])).next_int(127);
  if (divisor == 0) divisor = 1;
  const int64_t seed = kDividend / divisor;

  JavaRandom outer(seed);
  const int64_t skips = signed_byte(head[0]);
  for (int64_t i = 0; i < skips; ++i) outer.next_long();
  const int64_t inner_seed = outer.next_long();
  JavaRandom inner(inner_seed);

  uint8_t payload[64];
  const int64_t parts[8] = {
      signed_byte(head[4]),      static_cast<int64_t>(inner.next_long()),
      signed_byte(head[7]),      signed_byte(head[3]),
      static_cast<int64_t>(inner.next_long()), signed_byte(head[1]),
      static_cast<int64_t>(outer.next_long()), signed_byte(head[2])};
  for (int i = 0; i < 8; ++i) write_be64(payload + i * 8, parts[i]);

  uint8_t digest[16];
  Md5 md5;
  md5.update(payload, sizeof(payload));
  md5.final(digest);
  for (int i = 0; i < 8; ++i) key[i] = digest[i];
}

std::string decode_password(const std::string& encoded) {
  if (encoded.empty()) return {};
  std::vector<uint8_t> raw;
  if (!base64_decode(encoded, raw) || raw.size() < 16) return {};
  unsigned char key[8];
  derive_key(raw.data(), key);
  const std::vector<uint8_t> body(raw.begin() + 8, raw.end());
  const std::vector<uint8_t> plain = des_ecb_decrypt(body, key);
  if (plain.empty()) return {};
  const std::vector<uint8_t> unpadded = pkcs5_unpad(plain);
  return std::string(unpadded.begin(), unpadded.end());
}

std::string encode_password(const std::string& plaintext) {
  if (plaintext.empty()) return {};
  JavaRandom random = JavaRandom::from_entropy();
  unsigned char head[8];
  random.next_bytes(head, 8);
  unsigned char key[8];
  derive_key(head, key);
  const std::vector<uint8_t> body(plaintext.begin(), plaintext.end());
  const std::vector<uint8_t> cipher = des_ecb_encrypt(pkcs5_pad(body), key);
  std::vector<uint8_t> combined(head, head + 8);
  combined.insert(combined.end(), cipher.begin(), cipher.end());
  return base64_encode(combined);
}

bool looks_encoded(const std::string& value) {
  if (value.size() < 22) return false;
  std::vector<uint8_t> raw;
  if (!base64_decode(value, raw)) return false;
  return raw.size() >= 16 && raw.size() % 8 == 0;
}

}  // namespace fsc::crypto

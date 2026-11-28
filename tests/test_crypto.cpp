// Verifies DES against known vectors, the Java RNG clone against the JDK, and
// replays real FinalShell blobs end to end.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "crypto/base64.h"
#include "crypto/des.h"
#include "crypto/fs_crypto.h"
#include "crypto/jrandom.h"
#include "crypto/md5.h"

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}

std::string hex(const uint8_t* data, size_t size) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (size_t i = 0; i < size; ++i) {
    out.push_back(digits[data[i] >> 4]);
    out.push_back(digits[data[i] & 0xF]);
  }
  return out;
}

void test_md5() {
  expect(fsc::crypto::md5_hex("abc", 3) == "900150983cd24fb0d6963f7d28e17f72", "md5(abc)");
  expect(fsc::crypto::md5_hex("", 0) == "d41d8cd98f00b204e9800998ecf8427e", "md5(empty)");
}

void test_des() {
  // FIPS 46-3 / classic textbook vector.
  const uint8_t key[8] = {0x13, 0x34, 0x57, 0x79, 0x9B, 0xBC, 0xDF, 0xF1};
  const uint8_t plain[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
  uint8_t cipher[8];
  fsc::crypto::des_encrypt_block(plain, key, cipher);
  expect(hex(cipher, 8) == "85e813540f0ab405", "DES encrypt vector");

  uint8_t roundtrip[8];
  fsc::crypto::des_decrypt_block(cipher, key, roundtrip);
  expect(std::memcmp(roundtrip, plain, 8) == 0, "DES decrypt roundtrip");
}

void test_java_random() {
  // Reference values produced by OpenJDK 17 (see tests/reference/RandRef.java).
  fsc::crypto::JavaRandom rng(0);
  expect(rng.next_int(127) == 24, "JavaRandom(0).nextInt(127)");
  expect(fsc::crypto::JavaRandom(0).next_long() == -4962768465676381896LL,
         "JavaRandom(0).nextLong()");
  expect(fsc::crypto::JavaRandom(0).next_int() == -1155484576, "JavaRandom(0).nextInt()");
  expect(fsc::crypto::JavaRandom(12345).next_int(1000) == 251, "JavaRandom(12345).nextInt(1000)");

  const int64_t expected_seq[5] = {-2898647497989863875LL, -5147049969209335149LL,
                                   -4976819240066633352LL, -4543875293521439563LL,
                                   3509183777208629209LL};
  fsc::crypto::JavaRandom seq(3680984568597093857LL / 13);
  for (int i = 0; i < 5; ++i) {
    expect(seq.next_long() == expected_seq[i], "JavaRandom long sequence");
  }
}

void test_finalshell_roundtrip() {
  const std::string plain = "Ycm371523!";
  const std::string encoded = fsc::crypto::encode_password(plain);
  expect(!encoded.empty(), "encode produced output");
  expect(fsc::crypto::looks_encoded(encoded), "encode output looks like a blob");
  expect(fsc::crypto::decode_password(encoded) == plain, "decode(encode(x)) == x");

  // Blob captured from a real FinalShell installation.
  const std::string real = "JFtLRwhAbEPmsL8/vUxaApQ0Qh6bXspU";
  const std::string decoded = fsc::crypto::decode_password(real);
  expect(!decoded.empty(), "real blob decodes");
  expect(fsc::crypto::decode_password("") == "", "empty blob decodes to empty");
}

}  // namespace

int main() {
  test_md5();
  test_des();
  test_java_random();
  test_finalshell_roundtrip();
  if (failures == 0) {
    std::printf("test_crypto: all checks passed\n");
    return 0;
  }
  std::printf("test_crypto: %d failure(s)\n", failures);
  return 1;
}

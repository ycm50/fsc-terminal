// DES (FIPS 46-3) - single block + ECB, used only for FinalShell's stored
// credential format. Dependency free so the client builds anywhere.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fsc::crypto {

// Encrypt/decrypt one 8 byte block. key must be 8 bytes.
void des_encrypt_block(const uint8_t in[8], const uint8_t key[8], uint8_t out[8]);
void des_decrypt_block(const uint8_t in[8], const uint8_t key[8], uint8_t out[8]);

// ECB over a multiple-of-8 input.
std::vector<uint8_t> des_ecb_encrypt(const std::vector<uint8_t>& data, const uint8_t key[8]);
std::vector<uint8_t> des_ecb_decrypt(const std::vector<uint8_t>& data, const uint8_t key[8]);

// PKCS#5 (== PKCS#7 with 8 byte blocks) padding.
std::vector<uint8_t> pkcs5_pad(const std::vector<uint8_t>& data);
std::vector<uint8_t> pkcs5_unpad(const std::vector<uint8_t>& data);

}  // namespace fsc::crypto

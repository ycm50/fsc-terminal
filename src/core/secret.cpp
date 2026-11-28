#include "core/secret.h"

#include <vector>

#include <openssl/evp.h>
#include <openssl/rand.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dpapi.h>

#include "crypto/base64.h"
#include "core/json.h"
#include "core/config.h"
#include "core/paths.h"

namespace fsc {
namespace {

constexpr char kPrefix[] = "enc:";

}  // namespace

bool SecretStore::load_or_create_key(std::string* error) {
  // The vault lives next to the rest of the data (see core/paths.h).
  const std::string dir = paths::data_dir();
  ensure_directory(dir);
  const std::string path = dir + "\\vault.key";

  const std::string blob = read_text_file(path);
  if (blob.empty()) {
    unsigned char raw[32];
    if (RAND_bytes(raw, sizeof(raw)) != 1) {
      if (error) *error = "RAND_bytes failed";
      return false;
    }
    DATA_BLOB in{sizeof(raw), raw};
    DATA_BLOB out{0, nullptr};
    if (!CryptProtectData(&in, L"fsc vault", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &out)) {
      if (error) *error = "CryptProtectData failed";
      return false;
    }
    const std::string encoded =
        crypto::base64_encode(reinterpret_cast<uint8_t*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    if (!write_text_file(path, encoded)) {
      if (error) *error = "cannot write vault key";
      return false;
    }
    memcpy(key_, raw, sizeof(key_));
    ready_ = true;
    return true;
  }

  std::vector<uint8_t> sealed;
  if (!crypto::base64_decode(blob, sealed)) {
    if (error) *error = "vault key is corrupt";
    return false;
  }
  DATA_BLOB in{static_cast<DWORD>(sealed.size()), sealed.data()};
  DATA_BLOB out{0, nullptr};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
    if (error) *error = "CryptUnprotectData failed";
    return false;
  }
  if (out.cbData != sizeof(key_)) {
    LocalFree(out.pbData);
    if (error) *error = "vault key has unexpected size";
    return false;
  }
  memcpy(key_, out.pbData, sizeof(key_));
  LocalFree(out.pbData);
  ready_ = true;
  return true;
}

bool SecretStore::init(std::string* error) {
  if (ready_) return true;
  return load_or_create_key(error);
}

std::string SecretStore::seal(const std::string& plaintext) {
  if (plaintext.empty()) return {};
  if (!ready_ && !init()) return plaintext;
  unsigned char iv[12];
  if (RAND_bytes(iv, sizeof(iv)) != 1) return plaintext;
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return plaintext;
  std::vector<unsigned char> out(plaintext.size() + 32);
  int length = 0;
  int final_length = 0;
  bool ok = EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, key_, iv) == 1;
  ok = ok && EVP_EncryptUpdate(ctx, out.data(), &length,
                               reinterpret_cast<const unsigned char*>(plaintext.data()),
                               static_cast<int>(plaintext.size())) == 1;
  ok = ok && EVP_EncryptFinal_ex(ctx, out.data() + length, &final_length) == 1;
  unsigned char tag[16];
  ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, sizeof(tag), tag) == 1;
  EVP_CIPHER_CTX_free(ctx);
  if (!ok) return plaintext;

  std::vector<uint8_t> payload;
  payload.insert(payload.end(), iv, iv + sizeof(iv));
  payload.insert(payload.end(), tag, tag + sizeof(tag));
  payload.insert(payload.end(), out.begin(), out.begin() + length + final_length);
  return kPrefix + crypto::base64_encode(payload);
}

std::string SecretStore::open(const std::string& stored) {
  if (stored.empty()) return {};
  if (stored.rfind(kPrefix, 0) != 0) return stored;  // legacy / plaintext
  if (!ready_ && !init()) return {};
  std::vector<uint8_t> payload;
  if (!crypto::base64_decode(stored.substr(4), payload) || payload.size() < 28) return {};

  const unsigned char* iv = payload.data();
  const unsigned char* tag = payload.data() + 12;
  const unsigned char* cipher = payload.data() + 28;
  const int cipher_length = static_cast<int>(payload.size() - 28);

  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return {};
  std::vector<unsigned char> out(static_cast<size_t>(cipher_length) + 32);
  int length = 0;
  int final_length = 0;
  bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, key_, iv) == 1;
  ok = ok && EVP_DecryptUpdate(ctx, out.data(), &length, cipher, cipher_length) == 1;
  ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16,
                                 const_cast<unsigned char*>(tag)) == 1;
  ok = ok && EVP_DecryptFinal_ex(ctx, out.data() + length, &final_length) == 1;
  EVP_CIPHER_CTX_free(ctx);
  if (!ok) return {};
  return std::string(reinterpret_cast<char*>(out.data()),
                     static_cast<size_t>(length + final_length));
}

}  // namespace fsc

// At-rest protection for stored secrets.
//
// The AES key lives in %APPDATA%\fsc\vault.key, itself sealed with DPAPI
// (CryptProtectData, current user).  Secrets inside servers.json are stored as
// "enc:<base64(iv|tag|ciphertext)>" using AES-256-GCM via OpenSSL.
#pragma once

#include <string>

namespace fsc {

class SecretStore {
 public:
  // Prepares (or creates) the per-user key. Safe to call repeatedly.
  bool init(std::string* error = nullptr);

  std::string seal(const std::string& plaintext);
  std::string open(const std::string& stored);
  bool ready() const { return ready_; }

 private:
  bool load_or_create_key(std::string* error);
  unsigned char key_[32] = {};
  bool ready_ = false;
};

}  // namespace fsc

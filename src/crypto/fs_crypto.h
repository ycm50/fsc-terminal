// FinalShell credential format: base64( head[8] || DES-ECB(key(head)) ).
#pragma once

#include <string>

namespace fsc::crypto {

// Recompute the 8 byte DES key from the 8 byte header.
void derive_key(const unsigned char head[8], unsigned char key[8]);

// Decrypt a value produced by FinalShell. Empty input -> empty output.
std::string decode_password(const std::string& encoded);

// Encrypt a value into FinalShell's format (so imported configs stay usable
// by the original client).
std::string encode_password(const std::string& plaintext);

// True when the string looks like a FinalShell blob (decodes to >= 16 bytes,
// multiple of 8).
bool looks_encoded(const std::string& value);

}  // namespace fsc::crypto

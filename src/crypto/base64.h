#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fsc::crypto {

std::string base64_encode(const uint8_t* data, size_t length);
std::string base64_encode(const std::vector<uint8_t>& data);
bool base64_decode(const std::string& text, std::vector<uint8_t>& out);

}  // namespace fsc::crypto

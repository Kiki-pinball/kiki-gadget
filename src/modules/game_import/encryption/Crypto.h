#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace kiki::native::crypto {

long lastStatus();
int lastStage();

bool pbkdf2Sha256(std::string_view password,
                  const std::vector<std::uint8_t> &salt,
                  std::uint64_t iterations, size_t outputBytes,
                  std::vector<std::uint8_t> *output);
bool sha256(const std::vector<std::uint8_t> &input,
            std::vector<std::uint8_t> *output);

bool aesXtsCrypt(const std::vector<std::uint8_t> &key,
                 std::uint64_t firstSector, size_t sectorBytes,
                 const std::vector<std::uint8_t> &input, bool encrypt,
                 std::vector<std::uint8_t> *output);

}  // namespace kiki::native::crypto

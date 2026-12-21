#include "RawImageExtraction.h"
#include "RawImageExtractionTestSupport.h"

#include <cstring>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::extract::test_support {


bool expect(bool condition, const char *message) {
    if (condition) return true;
    std::cerr << "FAIL: " << message << '\n';
    return false;
}

void put16(std::vector<std::uint8_t> *bytes, size_t offset,
           std::uint16_t value) {
    (*bytes)[offset] = static_cast<std::uint8_t>(value);
    (*bytes)[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put32(std::vector<std::uint8_t> *bytes, size_t offset,
           std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        (*bytes)[offset + index] =
            static_cast<std::uint8_t>(value >> (index * 8));
}


}  // namespace kiki::native::extract::test_support

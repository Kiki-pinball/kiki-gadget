#pragma once

#include <cstdint>
#include <string>

namespace kiki::native::formats {

bool imageBin(const std::wstring &imagePath,
              const std::wstring &standalonePath, bool showStrings,
              std::wstring *output, std::wstring *error = nullptr);

}  // namespace kiki::native::formats

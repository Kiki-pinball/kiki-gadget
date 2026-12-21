#pragma once

#include <string_view>

namespace kiki::native::checkpoint {

bool isValidName(std::wstring_view name);
const wchar_t *nameRequirements();

}  // namespace kiki::native::checkpoint

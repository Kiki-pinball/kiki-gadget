#include "CheckpointName.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::checkpoint {

bool isValidName(std::wstring_view name) {
    return !name.empty() && name.size() <= 64u &&
           std::all_of(name.begin(), name.end(), [](wchar_t character) {
               return std::iswalnum(character) || character == L'.' ||
                      character == L'_' || character == L'-';
           });
}

const wchar_t *nameRequirements() {
    return L"Checkpoint names use 1-64 letters, numbers, dots, dashes, or underscores.";
}

}  // namespace kiki::native::checkpoint

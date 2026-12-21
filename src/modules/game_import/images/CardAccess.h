#pragma once

#include "CardSupport.h"
#include "../filesystem/ext/Ext.h"

namespace kiki::native::card {

inline bool ready(bool encrypted, const std::wstring &, std::wstring *error) {
    return readable(encrypted, error);
}

inline std::unique_ptr<ext::RandomAccessSource> open(
    const std::wstring &, std::uint64_t, std::uint64_t, const std::wstring &, std::wstring *error) {
    readable(true, error);
    return {};
}

}  // namespace kiki::native::card

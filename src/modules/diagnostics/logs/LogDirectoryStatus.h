#pragma once

#include <string>

namespace kiki::native::log_directory_status {

enum class Availability {
    Missing,
    Empty,
    Ready,
    Unreadable,
};

Availability inspect(const std::wstring &directory);

}  // namespace kiki::native::log_directory_status

#include "LogDirectoryStatus.h"

#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::log_directory_status {

Availability inspect(const std::wstring &directory) {
    if (directory.empty()) return Availability::Missing;
    std::error_code failure;
    if (!fs::exists(fs::path(directory), failure))
        return failure ? Availability::Unreadable : Availability::Missing;
    if (!fs::is_directory(fs::path(directory), failure) || failure)
        return Availability::Unreadable;
    for (const fs::directory_entry &entry :
         fs::directory_iterator(fs::path(directory), failure)) {
        if (failure) return Availability::Unreadable;
        if (entry.is_regular_file(failure) && !failure)
            return Availability::Ready;
    }
    return failure ? Availability::Unreadable : Availability::Empty;
}

}  // namespace kiki::native::log_directory_status

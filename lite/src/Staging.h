#pragma once

#include "Workflow.h"
#include "Strings.h"
#include "modules/game_import/extraction/RomSetStage.h"

namespace kiki::lite {
namespace io = native::io;

// Publish a single complete child with an exclusive rename on the same volume.
// A rollback only owns the fresh directory reserved by this operation.
class Staging {
public:
    Staging() = default;
    Staging(const Staging &) = delete;
    Staging &operator=(const Staging &) = delete;
    ~Staging() {
        if (folder_.path.empty()) return;
        std::error_code ignored;
        fs::remove_all(folder_.path, ignored);
        folder_.path.clear();
    }
    bool begin(const fs::path &parent, std::wstring &error) {
        std::error_code ec;
        if (!parent.is_absolute() || !fs::is_directory(parent, ec)) {
            error = strings::missingFolder + io::name(parent);
            return false;
        }
        if (!folder_.reserve(parent, &error, L".kiki-lite")) {
            error = strings::notWritable + io::name(parent);
            return false;
        }
#ifndef _WIN32
        fs::permissions(folder_.path, fs::perms::owner_all, ec);
        if (ec) {
            error = strings::permissions;
            return false;
        }
#endif
        return true;
    }
    const fs::path &path() const { return folder_.path; }
    void retain() { folder_.path.clear(); }

private:
    native::rom_set_install::stage::VerificationDirectory folder_;
};

inline bool unused(const fs::path &path, std::wstring &error) {
    std::error_code ec;
    if (fs::symlink_status(path, ec).type() == fs::file_type::not_found &&
        (!ec || ec == std::errc::no_such_file_or_directory)) return true;
    error = strings::occupied +
            io::name(path);
    return false;
}

inline bool publish(const fs::path &staged, const fs::path &destination, Task &task, std::wstring &error) {
    for (unsigned attempt = 0; ; ++attempt) {
        if (task.cancelled) {
            error = strings::cancelled;
            return false;
        }
        if (io::publishNew(staged, destination)) return true;
#ifdef _WIN32
        // A file indexer or scanner may briefly hold a newly written VPX file.
        const auto code = GetLastError();
        if (attempt < 30 && (code == ERROR_ACCESS_DENIED || code == ERROR_SHARING_VIOLATION)) {
            Sleep(100);
            continue;
        }
#endif
        const auto why = io::lastError();
        error = strings::createError + io::name(destination) + L". " + why;
        return false;
    }
}
} // namespace kiki::lite

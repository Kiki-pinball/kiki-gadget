#pragma once

#include "../../../platform/ImportFile.h"
#include "RomSetInstallation.h"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

namespace kiki::native::rom_set_install::stage {
namespace fs = std::filesystem;

bool identifySet(const std::wstring &path, Result *identity, std::wstring *error);
bool chooseName(Result *game, const std::wstring &directory,
                const SetNameResolver &resolver, std::wstring *error);

struct SetChecks {
    bool full = true;
    bool member = false;
    bool legacy = false;
    std::string legacyGameSha256;
};

bool verifyAndPublish(const std::wstring &staged, Result &game,
                      const extract::ProgressCallback &progress,
                      std::wstring *error, const SetChecks &checks = {});

inline void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

inline bool selectTableFolder(const std::wstring &table, const Result &game,
                              std::wstring &directory, std::wstring *error) {
    if (table.empty() || game.platform != "spike2") return true;
    const auto roms = io::path(table) / "pinmame" / "roms";
    std::error_code ec;
    fs::create_directories(roms, ec);
    if (ec) {
        setError(error, L"Cannot create the table ROM folder: " + io::name(roms));
        return false;
    }
    directory = io::name(roms);
    return true;
}

inline bool checkSpace(const std::wstring &directory, std::uint64_t bytes, std::wstring *error) {
    std::uintmax_t available = 0;
    const bool known = io::availableBytes(io::path(directory), available);
    if (!known || available < bytes) {
        setError(error, !known ? L"Cannot check free space in " + directory
            : L"Not enough free space for this conversion step. Required: " +
              std::to_wstring((bytes + 1048575) / 1048576) + L" MiB; available: " +
              std::to_wstring(available / 1048576) + L" MiB. The old installation and saves are unchanged.");
        return false;
    }
    return true;
}

// A crashed verifier may leave its files behind. Reserve a new directory
// rather than taking ownership of any earlier or concurrently written file.
struct VerificationDirectory {
    fs::path path;
    bool reserve(const fs::path &parent, std::wstring *error, const std::wstring &label = L".kiki-verify") {
        const auto prefix = label + L"-" +
            std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()) + L"-";
        for (unsigned attempt = 0; attempt < 64; ++attempt) {
            const auto candidate = parent / io::path(prefix + std::to_wstring(attempt));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) {
                path = candidate;
                return true;
            }
            if (ec && ec != std::errc::file_exists) break;
        }
        setError(error, L"Cannot reserve a private ROM set verification folder.");
        return false;
    }
    ~VerificationDirectory() {
        std::error_code ignored;
        if (!path.empty()) fs::remove(path, ignored); // Empty only.
    }
};

// Removes the expanded card image however the install ends.
struct TemporaryImage {
    std::wstring path;
    ~TemporaryImage() {
        if (!path.empty()) io::removeFile(path);
    }
};

}  // namespace kiki::native::rom_set_install::stage

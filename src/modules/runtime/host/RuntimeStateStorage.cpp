#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "RuntimeSaveUpgrade.h"

#include "../loading/RuntimeInstallation.h"
#include "../../game_import/archive/rom_set/RomSet.h"

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

namespace kiki::native::detail {

bool inspectStateDirectory(const std::wstring &base,
                           const std::filesystem::path &relative,
                           bool *exists, std::wstring *error) {
    std::filesystem::path current(base);
    for (const auto &component : relative) {
        current /= component;
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD code = GetLastError();
            if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
                if (exists) *exists = false;
                return true;
            }
            if (error)
                *error = L"Cannot inspect writable state " + current.wstring() +
                         L": " + windowsError(code);
            return false;
        }
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            if (error)
                *error = L"Writable state namespace is not a directory: " +
                         current.wstring();
            return false;
        }
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            if (error)
                *error = L"Writable state namespace must not be a link or junction: " +
                         current.wstring();
            return false;
        }
    }
    if (exists) *exists = true;
    return true;
}

bool sternSystemRootPresent(const std::wstring &sysroot, SternRootInfo *info) {
    if (info) *info = {};
    if (directoryExists(sysroot)) return true;
    rom_set::SetInspection set;
    std::uint8_t elfClass = 0;
    if (!regularFile(sysroot) ||
        !rom_set::inspectRomSet(sysroot, &set, nullptr, info ? &elfClass : nullptr) ||
        !set.selfContained) return false;
    if (info) *info = {true, elfClass};
    return true;
}

bool seedStateNamespaces(const std::wstring &sysroot,
                         const std::wstring &state, std::wstring *error) {
    const std::array<std::filesystem::path, 4> namespaces{
        L"connectivity", L"data", L"tmp", std::filesystem::path(L"var") / L"tmp"};
    std::vector<std::filesystem::path> missing;
    for (const auto &name : namespaces) {
        bool exists = false;
        if (!inspectStateDirectory(state, name, &exists, error)) return false;
        if (!exists) missing.push_back(name);
    }
    if (missing.empty()) return true;

    const std::filesystem::path statePath(state);
    const std::filesystem::path staging =
        statePath.parent_path() /
        (L"." + statePath.filename().wstring() + L".kiki-seed-" +
         std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    std::error_code failure;
    std::filesystem::create_directories(staging, failure);
    if (failure) {
        if (error)
            *error = L"Cannot create state staging directory: " +
                     wide(failure.message());
        return false;
    }

    auto cleanup = [&staging]() {
        std::error_code ignored;
        std::filesystem::remove_all(staging, ignored);
    };
    // A self-contained ROM set is a file whose root/ is the Stern root.
    const bool romSet = std::filesystem::is_regular_file(sysroot, failure);
    failure.clear();
    for (const auto &name : missing) {
        const std::filesystem::path source = std::filesystem::path(sysroot) / name;
        const std::filesystem::path destination = staging / name;
        std::filesystem::create_directories(destination.parent_path(), failure);
        if (!failure && romSet) {
            std::wstring copyError;
            if (!rom_set::copyRomSetDirectory(sysroot, utf8(name.generic_wstring()),
                                              destination.wstring(), &copyError)) {
                if (error)
                    *error = L"Cannot seed writable state namespace " +
                             name.wstring() + L": " + copyError;
                cleanup();
                return false;
            }
            continue;
        }
        if (!failure && std::filesystem::is_directory(source, failure)) {
            failure.clear();
            std::filesystem::copy(
                source, destination,
                std::filesystem::copy_options::recursive |
                    std::filesystem::copy_options::copy_symlinks,
                failure);
        } else if (!failure) {
            failure.clear();
            std::filesystem::create_directories(destination, failure);
        }
        if (failure) {
            if (error)
                *error = L"Cannot seed writable state namespace " +
                         name.wstring() + L": " + wide(failure.message());
            cleanup();
            return false;
        }
    }

    std::vector<std::filesystem::path> promoted;
    for (const auto &name : missing) {
        const std::filesystem::path destination = statePath / name;
        std::filesystem::create_directories(destination.parent_path(), failure);
        if (!failure)
            std::filesystem::rename(staging / name, destination, failure);
        if (failure) {
            for (const auto &rollback : promoted) {
                std::error_code ignored;
                std::filesystem::remove_all(statePath / rollback, ignored);
            }
            if (error)
                *error = L"Cannot promote writable state namespace " +
                         name.wstring() + L": " + wide(failure.message());
            cleanup();
            return false;
        }
        promoted.push_back(name);
    }
    cleanup();
    return true;
}

static bool prepareGameStateWithPolicy(const std::wstring &sysrootInput, const std::wstring &stateInput,
                       const std::wstring &profile, std::wstring *error,
                       bool protectProgress, std::wstring *progressNotice) {
    namespace fs = std::filesystem;
    const auto sysroot = extendedLengthPath(rom_set::systemPath(sysrootInput));
    const auto state = extendedLengthPath(stateInput);
    std::string installation;
    if (!installationIdFromProfileId(profile, &installation, error)) return false;
    if (sysrootInput.empty() || stateInput.empty() || pathsOverlap(sysroot, state)) {
        if (error) *error = L"Writable state must be outside the ROM root.";
        return false;
    }
    // Validate before creating anything: a missing ROM must not manufacture
    // an apparently usable but empty save directory.
    std::error_code kind;
    if (fs::is_regular_file(sysroot, kind)) {
        rom_set::SetInspection inspection;
        std::wstring setError;
        if (!rom_set::inspectRomSet(sysroot, &inspection, &setError) || !inspection.selfContained) {
            if (error)
                *error = !setError.empty() ? setError
                    : L"The ROM set has no Stern root under root/. Install the game again from its Stern image.";
            return false;
        }
    } else for (const fs::path &name : {fs::path(L"data"), fs::path(L"connectivity"),
                               fs::path(L"tmp"), fs::path(L"var/tmp")}) {
        bool exists = false;
        if (!inspectStateDirectory(sysroot, name, &exists, error)) return false;
        if (!exists) {
            if (error) *error = L"The ROM root is missing " + name.wstring();
            return false;
        }
    }
    if (!ensureDirectory(directoryOf(state), error)) return false;
    const std::wstring gadgetLock = joinPath(directoryOf(state),
        L"." + fileNameOf(state) + L".kiki-session.lock");
    const std::wstring pluginLock = state + L".kiki.lock";
    HANDLE first = CreateFileW(gadgetLock.c_str(), GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE second = first == INVALID_HANDLE_VALUE ? INVALID_HANDLE_VALUE :
        CreateFileW(pluginLock.c_str(), GENERIC_READ | GENERIC_WRITE,
            0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (first == INVALID_HANDLE_VALUE || second == INVALID_HANDLE_VALUE) {
        if (error) *error = L"The game state is in use or cannot be locked.";
        if (first != INVALID_HANDLE_VALUE) CloseHandle(first);
        return false;
    }
    bool ok = false;
    do {
        bool exists = false;
        if (!inspectStateDirectory(directoryOf(state), fs::path(fileNameOf(state)),
                                   &exists, error)) break;
        std::wstring progressError;
        if (!carryForwardGameSave(state, profile, &progressError)) {
            if (protectProgress) {
                if (error) *error = progressError;
                break;
            }
            // A failed optional import must leave a usable current state, not
            // a half-applied transaction. Recover before seeding missing defaults.
            if (!recoverSaveUpgrade(state, error)) break;
            if (progressNotice) *progressNotice = L"Optional progress preparation skipped; existing saves retained: " + progressError;
        }
        if (!ensureDirectory(state, error)) break;
        // Reject foreign identity before touching its namespaces.
        if (fs::exists(fs::path(state) / L".kiki-state-v1") &&
            !ensureStateIdentityMarker(state, profile, error)) break;
        if (!seedStateNamespaces(sysroot, state, error)) break;
        ok = ensureStateIdentityMarker(state, profile, error);
    } while (false);
    CloseHandle(second);
    CloseHandle(first);
    return ok;
}

bool prepareGameState(const std::wstring &sysroot, const std::wstring &state,
                      const std::wstring &profile, std::wstring *error) {
    return prepareGameStateWithPolicy(sysroot, state, profile, error, true, nullptr);
}

bool prepareGameStateForLaunch(const std::wstring &sysroot, const std::wstring &state,
                              const std::wstring &profile, std::wstring *error,
                              std::wstring *progressNotice) {
    if (error) error->clear();
    if (progressNotice) progressNotice->clear();
    return prepareGameStateWithPolicy(sysroot, state, profile, error,
        requiresProgressReview(profile), progressNotice);
}

bool hashFileSha256(const std::wstring &path, std::string *digest,
                    std::wstring *error) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    HANDLE file = INVALID_HANDLE_VALUE;
    std::vector<UCHAR> object;
    std::array<UCHAR, 32> bytes{};
    DWORD objectLength = 0;
    DWORD returned = 0;
    bool success = false;

    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status < 0) {
        if (error) *error = L"Windows could not initialize SHA-256.";
        goto done;
    }
    status = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                               reinterpret_cast<PUCHAR>(&objectLength),
                               sizeof(objectLength), &returned, 0);
    if (status < 0 || objectLength == 0) {
        if (error) *error = L"Windows could not size the SHA-256 state.";
        goto done;
    }
    object.resize(objectLength);
    status = BCryptCreateHash(algorithm, &hash, object.data(), objectLength,
                              nullptr, 0, 0);
    if (status < 0) {
        if (error) *error = L"Windows could not create the SHA-256 state.";
        goto done;
    }
    file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                       OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error)
            *error = L"Cannot read game executable " + path + L": " +
                     windowsError(GetLastError());
        goto done;
    }
    {
        std::array<UCHAR, 1024 * 1024> buffer{};
        DWORD count = 0;
        do {
            if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()),
                          &count, nullptr)) {
                if (error)
                    *error = L"Cannot hash game executable: " +
                             windowsError(GetLastError());
                goto done;
            }
            if (count && BCryptHashData(hash, buffer.data(), count, 0) < 0) {
                if (error) *error = L"Windows could not hash the game executable.";
                goto done;
            }
        } while (count != 0);
    }
    if (BCryptFinishHash(hash, bytes.data(), static_cast<ULONG>(bytes.size()),
                         0) < 0) {
        if (error) *error = L"Windows could not finish the game hash.";
        goto done;
    }
    {
        static constexpr char digits[] = "0123456789abcdef";
        digest->clear();
        digest->reserve(bytes.size() * 2);
        for (const UCHAR byte : bytes) {
            digest->push_back(digits[byte >> 4]);
            digest->push_back(digits[byte & 0x0f]);
        }
    }
    success = true;

done:
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    return success;
}

}  // namespace kiki::native::detail

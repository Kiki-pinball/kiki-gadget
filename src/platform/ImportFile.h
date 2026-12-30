#pragma once

// File primitives shared by the card, partition and ZIP readers. Keep the
// native wide path on Windows and use UTF-8 at the POSIX filesystem boundary.
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "windows/PortableEnvironment.h"
#else
#include <cerrno>
#include <codecvt>
#include <fcntl.h>
#include <locale>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <linux/fs.h>
#elif defined(__APPLE__)
#include <stdio.h>
#endif
#endif

namespace kiki::native {
#ifndef _WIN32
inline std::wstring wide(const std::string &text) {
    try {
        std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
        auto result = converter.from_bytes(text);
        if (converter.converted() != text.size() ||
            std::any_of(result.begin(), result.end(), [](wchar_t c) { return c >= 0xd800 && c <= 0xdfff; }))
            return {};
        return result;
    } catch (const std::range_error &) { return {}; }
}
inline std::string utf8(const std::wstring &text) {
    try { return std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.to_bytes(text); }
    catch (const std::range_error &) { return {}; }
}
#endif

namespace io {
namespace fs = std::filesystem;
inline fs::path path(const std::wstring &name) {
#ifdef _WIN32
    return fs::path(name);
#else
    return fs::path(utf8(name));
#endif
}
inline std::wstring name(const fs::path &path) {
#ifdef _WIN32
    return path.native();
#else
    return wide(path.native());
#endif
}
inline bool equalCase(std::wstring_view left, std::wstring_view right) {
    return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin(),
        [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); });
}
inline std::wstring lastError() {
#ifdef _WIN32
    return windowsError(GetLastError());
#else
    return wide(std::error_code(errno, std::generic_category()).message());
#endif
}

// MinGW's filesystem::space resolves UNC names against the current drive.
inline bool availableBytes(const fs::path &directory, std::uintmax_t &bytes) {
#ifdef _WIN32
    auto folder = extendedLengthPath(directory.native());
    if (folder.empty()) return false;
    if (folder.back() != L'\\') folder += L'\\';
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(folder.c_str(), &available, nullptr, nullptr)) return false;
    bytes = available.QuadPart;
    return true;
#else
    std::error_code ec;
    bytes = fs::space(directory, ec).available;
    return !ec;
#endif
}

// Publish staged files and whole table directories without ever replacing a
// destination created by a concurrent installer, including an empty folder.
inline bool publishNew(const fs::path &from, const fs::path &to) {
#ifdef _WIN32
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
#elif defined(__APPLE__)
    return renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) == 0;
#elif defined(__linux__)
    if (syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0)
        return true;
    if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP) return false;
    // Some mounts (notably WSL's 9P Windows drives) lack RENAME_NOREPLACE.
    // Reserve the destination atomically. Never use exists() + rename().
    struct stat source{};
    if (lstat(from.c_str(), &source) != 0) return false;
    if (S_ISREG(source.st_mode)) {
        if (::link(from.c_str(), to.c_str()) != 0) return false;
        ::unlink(from.c_str());
        return true;
    }
    if (!S_ISDIR(source.st_mode) || ::mkdir(to.c_str(), 0700) != 0) return false;
    // POSIX can only replace an empty directory. A file created inside the
    // reservation by another writer makes both rename and rmdir fail safely.
    if (::rename(from.c_str(), to.c_str()) == 0) return true;
    const auto code = errno;
    ::rmdir(to.c_str());
    errno = code;
    return false;
#else
#error "A no-replace rename is required on this platform."
#endif
}

inline void removeFile(const std::wstring &file) {
#ifdef _WIN32
    DeleteFileW(file.c_str());
#else
    unlink(path(file).c_str());
#endif
}

class File {
public:
    File() = default;
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File() { close(); }

    explicit operator bool() const { return handle_ != invalid(); }
    void close() {
        if (!*this) return;
#ifdef _WIN32
        CloseHandle(handle_);
#else
        ::close(handle_);
#endif
        handle_ = invalid();
    }
    bool open(const std::wstring &file) {
        close();
#ifdef _WIN32
        handle_ = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
        LARGE_INTEGER bytes{};
        if (!*this || !GetFileSizeEx(handle_, &bytes) || bytes.QuadPart < 0) return false;
        size_ = static_cast<std::uint64_t>(bytes.QuadPart);
#else
        handle_ = ::open(path(file).c_str(), O_RDONLY | O_CLOEXEC);
        struct stat info{};
        if (!*this || fstat(handle_, &info) || !S_ISREG(info.st_mode) || info.st_size < 0) return false;
        size_ = static_cast<std::uint64_t>(info.st_size);
#endif
        return true;
    }
    std::uint64_t size() const { return size_; }
    bool read(std::uint64_t at, void *data, std::size_t count) const {
        if (at > size_ || count > size_ - at) return false;
#ifdef _WIN32
        LARGE_INTEGER pos{};
        pos.QuadPart = static_cast<LONGLONG>(at);
        DWORD got = 0;
        return count <= MAXDWORD && SetFilePointerEx(handle_, pos, nullptr, FILE_BEGIN) &&
               ReadFile(handle_, data, static_cast<DWORD>(count), &got, nullptr) && got == count;
#else
        while (count) {
            const auto got = pread(handle_, data, count, static_cast<off_t>(at));
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) return false;
            data = static_cast<char *>(data) + got;
            count -= got;
            at += got;
        }
        return true;
#endif
    }
    bool create(const std::wstring &file) {
        close();
#ifdef _WIN32
        handle_ = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
#else
        handle_ = ::open(path(file).c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
#endif
        return static_cast<bool>(*this);
    }
    bool write(const void *data, std::size_t count) {
        while (count) {
#ifdef _WIN32
            DWORD wrote = 0;
            const auto n = static_cast<DWORD>(std::min<std::size_t>(count, 1U << 30));
            if (!WriteFile(handle_, data, n, &wrote, nullptr) || !wrote) return false;
#else
            const auto wrote = ::write(handle_, data, count);
            if (wrote < 0 && errno == EINTR) continue;
            if (wrote <= 0) return false;
#endif
            data = static_cast<const char *>(data) + wrote;
            count -= wrote;
        }
        return true;
    }
    bool seek(std::uint64_t at) {
        if (at > INT64_MAX) return false;
#ifdef _WIN32
        LARGE_INTEGER pos{};
        pos.QuadPart = static_cast<LONGLONG>(at);
        return SetFilePointerEx(handle_, pos, nullptr, FILE_BEGIN) != 0;
#else
        return lseek(handle_, static_cast<off_t>(at), SEEK_SET) >= 0;
#endif
    }
    bool flush() {
#ifdef _WIN32
        return FlushFileBuffers(handle_) != 0;
#else
        return fsync(handle_) == 0;
#endif
    }

private:
#ifdef _WIN32
    static HANDLE invalid() { return INVALID_HANDLE_VALUE; }
    HANDLE handle_ = invalid();
#else
    static int invalid() { return -1; }
    int handle_ = invalid();
#endif
    std::uint64_t size_ = 0;
};
} // namespace io
} // namespace kiki::native

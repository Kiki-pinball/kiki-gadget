#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "FormatSupport.h"

#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <array>

namespace kiki::native::formats::detail {
namespace {

class Reader {
public:
    ~Reader() {
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
    }

    bool open(const std::wstring &path, std::wstring *error) {
        file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS,
                            nullptr);
        LARGE_INTEGER size{};
        if (file_ == INVALID_HANDLE_VALUE || !GetFileSizeEx(file_, &size) ||
            size.QuadPart < 0) {
            setError(error, L"Cannot open package " + path + L": " +
                                windowsError(GetLastError()));
            return false;
        }
        size_ = static_cast<std::uint64_t>(size.QuadPart);
        return true;
    }

    bool read(std::uint64_t offset, void *output, size_t bytes,
              std::wstring *error) const {
        if (offset > size_ || bytes > size_ - offset || bytes > MAXDWORD) {
            setError(error, L"A package structure points outside the file.");
            return false;
        }
        LARGE_INTEGER position{};
        position.QuadPart = static_cast<LONGLONG>(offset);
        DWORD got = 0;
        if (SetFilePointerEx(file_, position, nullptr, FILE_BEGIN) &&
            ReadFile(file_, output, static_cast<DWORD>(bytes), &got, nullptr) &&
            got == bytes)
            return true;
        setError(error, L"The package is truncated or unreadable.");
        return false;
    }

    std::uint64_t size() const { return size_; }

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::uint64_t size_ = 0;
};

}  // namespace

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

std::uint32_t u32(const std::uint8_t *bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 |
           static_cast<std::uint32_t>(bytes[3]) << 24;
}

std::uint64_t u64(const std::uint8_t *bytes) {
    return static_cast<std::uint64_t>(u32(bytes)) |
           static_cast<std::uint64_t>(u32(bytes + 4)) << 32;
}

bool readPrefix(const std::wstring &path, size_t maximum,
                std::vector<std::uint8_t> *bytes, std::wstring *error) {
    Reader reader;
    if (!reader.open(path, error)) return false;
    const size_t amount = static_cast<size_t>(
        std::min<std::uint64_t>(reader.size(), maximum));
    bytes->resize(amount);
    return reader.read(0, bytes->data(), bytes->size(), error);
}

}  // namespace kiki::native::formats::detail

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Publisher.h"

#include <windows.h>

namespace kiki::publisher {
namespace {

std::wstring windowsError(DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<wchar_t *>(&buffer), 0, nullptr);
    std::wstring output = length && buffer ? std::wstring(buffer, length)
                                           : std::to_wstring(code);
    if (buffer) LocalFree(buffer);
    while (!output.empty() &&
           (output.back() == L'\r' || output.back() == L'\n' ||
            output.back() == L' '))
        output.pop_back();
    return output;
}

}  // namespace

bool readFile(const std::wstring &path, size_t maximum, Bytes *bytes,
              std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    LARGE_INTEGER size{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size) ||
        size.QuadPart <= 0 ||
        static_cast<std::uint64_t>(size.QuadPart) > maximum) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        if (error) *error = L"Cannot read " + path + L".";
        return false;
    }
    bytes->assign(static_cast<size_t>(size.QuadPart), 0);
    DWORD read = 0;
    const bool ok = ReadFile(file, bytes->data(),
                             static_cast<DWORD>(bytes->size()), &read,
                             nullptr) && read == bytes->size();
    CloseHandle(file);
    if (!ok && error) *error = L"Cannot read every byte from " + path + L".";
    return ok;
}

bool writeNew(const std::wstring &path, const std::uint8_t *data, size_t size,
              std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = L"Cannot create " + path + L": " +
                            windowsError(GetLastError());
        return false;
    }
    DWORD written = 0;
    const bool ok = size <= MAXDWORD &&
        WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) &&
        written == size && FlushFileBuffers(file);
    const DWORD failure = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(path.c_str());
        if (error) *error = L"Cannot write " + path + L": " +
                            windowsError(failure);
    }
    return ok;
}

bool writeAtomic(const std::wstring &path, std::string_view bytes,
                 std::wstring *error) {
    const std::wstring temporary = path + L".kiki-publish-" +
                                   std::to_wstring(GetCurrentProcessId());
    DeleteFileW(temporary.c_str());
    if (!writeNew(temporary,
                  reinterpret_cast<const std::uint8_t *>(bytes.data()),
                  bytes.size(), error))
        return false;
    if (MoveFileExW(temporary.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    const DWORD failure = GetLastError();
    DeleteFileW(temporary.c_str());
    if (error) *error = L"Cannot publish " + path + L": " +
                        windowsError(failure);
    return false;
}

}  // namespace kiki::publisher

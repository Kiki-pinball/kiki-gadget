#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "PortableEnvironment.h"

namespace kiki::native {
namespace {

std::wstring timestampPrefix() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t buffer[40]{};
    swprintf_s(buffer, L"[%04u-%02u-%02u %02u:%02u:%02u.%03u] ", time.wYear,
               time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
               time.wMilliseconds);
    return buffer;
}

}  // namespace

SessionLog::~SessionLog() {
    if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
}

bool SessionLog::open(const std::wstring &path, std::wstring *error) {
    if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
    file_ = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
        if (error)
            *error = L"Cannot open session log " + path + L": " +
                     windowsError(GetLastError());
        return false;
    }
    path_ = path;
    write(L"Kiki native session started");
    return true;
}

void SessionLog::write(const std::wstring &message) {
    std::lock_guard<std::mutex> guard(mutex_);
    if (file_ == INVALID_HANDLE_VALUE) return;
    const std::string line = utf8(timestampPrefix() + message + L"\r\n");
    DWORD written = 0;
    WriteFile(file_, line.data(), static_cast<DWORD>(line.size()), &written,
              nullptr);
    FlushFileBuffers(file_);
}

}  // namespace kiki::native

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ScannerPort.h"

#include "PlayerScan.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

namespace kiki::native::ic {
namespace {

/* COM10 and above are reachable only through the device namespace, and the
 * prefix is harmless below that, so every port opens the same way. */
std::wstring devicePath(const std::wstring &port) {
    return port.rfind(L"\\.\\", 0) == 0 ? port : L"\\.\\" + port;
}

}  // namespace

ScannerPort::~ScannerPort() { close(); }

bool ScannerPort::open(const std::wstring &port, unsigned baud,
                       std::wstring *error) {
    close();
    if (port.empty()) {
        if (error) *error = L"No scanner port is configured.";
        return false;
    }
    HANDLE handle =
        CreateFileW(devicePath(port).c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                    nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        if (error)
            *error = L"Cannot open " + port + L": " +
                     windowsError(GetLastError());
        return false;
    }
    DCB line{};
    line.DCBlength = sizeof(line);
    if (!GetCommState(handle, &line)) {
        if (error)
            *error = L"Cannot read the settings of " + port + L": " +
                     windowsError(GetLastError());
        CloseHandle(handle);
        return false;
    }
    line.BaudRate = baud;
    line.ByteSize = 8;
    line.Parity = NOPARITY;
    line.StopBits = ONESTOPBIT;
    line.fBinary = TRUE;
    line.fParity = FALSE;
    line.fOutxCtsFlow = FALSE;
    line.fOutxDsrFlow = FALSE;
    line.fDsrSensitivity = FALSE;
    line.fOutX = FALSE;
    line.fInX = FALSE;
    line.fAbortOnError = FALSE;
    /* Readers commonly treat DTR and RTS as "a host is listening" and stay
     * silent until both are asserted. */
    line.fDtrControl = DTR_CONTROL_ENABLE;
    line.fRtsControl = RTS_CONTROL_ENABLE;
    if (!SetCommState(handle, &line)) {
        if (error)
            *error = L"Cannot configure " + port + L" for 8-N-1 at " +
                     std::to_wstring(baud) + L" baud: " +
                     windowsError(GetLastError());
        CloseHandle(handle);
        return false;
    }
    /* Hand back whatever has already arrived and never wait. */
    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout = MAXDWORD;
    if (!SetCommTimeouts(handle, &timeouts)) {
        if (error)
            *error = L"Cannot set the read timeouts of " + port + L": " +
                     windowsError(GetLastError());
        CloseHandle(handle);
        return false;
    }
    PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR);
    handle_ = handle;
    port_ = port;
    buffer_.clear();
    if (error) error->clear();
    return true;
}

void ScannerPort::close() {
    if (handle_) CloseHandle(static_cast<HANDLE>(handle_));
    handle_ = nullptr;
    port_.clear();
    buffer_.clear();
}

bool ScannerPort::poll(std::vector<std::string> *scans, std::wstring *error) {
    if (!scans) return false;
    if (!handle_) {
        if (error) *error = L"The scanner port is not open.";
        return false;
    }
    char chunk[256];
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(static_cast<HANDLE>(handle_), chunk,
                      static_cast<DWORD>(sizeof(chunk)), &read, nullptr)) {
            const DWORD failure = GetLastError();
            const std::wstring lost = port_;
            close();
            if (error)
                *error = L"Lost the scanner on " + lost + L": " +
                         windowsError(failure);
            return false;
        }
        if (!read) break;
        buffer_.append(chunk, read);
        if (read < sizeof(chunk)) break;
    }
    for (std::string &scan : extractScans(&buffer_))
        scans->push_back(std::move(scan));
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::ic

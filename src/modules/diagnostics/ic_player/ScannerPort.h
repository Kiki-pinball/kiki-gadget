#pragma once

#include <string>
#include <vector>

namespace kiki::native::ic {

/* A serial (RS-232 or USB-CDC) barcode reader.
 *
 * Reading the scanner on its own port rather than as a keyboard is what makes
 * a login scan safe while a table is in focus: VPX never sees the characters,
 * so scanning cannot also press table keys, and which window owns the
 * keyboard stops mattering.
 *
 * Every call returns immediately, because the port is serviced from the
 * application's existing window timer and must not stall the message loop. */
class ScannerPort {
public:
    ScannerPort() = default;
    ~ScannerPort();
    ScannerPort(const ScannerPort &) = delete;
    ScannerPort &operator=(const ScannerPort &) = delete;

    /* Opens `port` ("COM3") at `baud`, 8-N-1, no flow control. */
    bool open(const std::wstring &port, unsigned baud, std::wstring *error);
    void close();
    bool isOpen() const { return handle_ != nullptr; }
    const std::wstring &port() const { return port_; }

    /* Appends every scan completed since the last call. Returns false and
     * closes the port once the reader goes away, so a caller polling on a
     * timer reports the loss a single time instead of on every tick. */
    bool poll(std::vector<std::string> *scans, std::wstring *error);

private:
    void *handle_ = nullptr;
    std::wstring port_;
    std::string buffer_;
};

}  // namespace kiki::native::ic

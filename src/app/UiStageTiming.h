#pragma once

#include "platform/windows/PortableEnvironment.h"

namespace kiki::native {

// The outer message timer cannot distinguish a launch callback from other
// work on the same tick. Keep normal frames free of formatting and file I/O.
class UiStageTiming {
    SessionLog *log_;
    ULONGLONG start_;
public:
    UiStageTiming(SessionLog *log, const LaunchSettings *settings)
        : log_(settings && settings->debugLogs ? log : nullptr),
          start_(log_ ? GetTickCount64() : 0) {}
    void mark(const wchar_t *stage) {
        if (!log_) return;
        const auto now = GetTickCount64();
        const auto elapsed = now - start_;
        start_ = now;
        if (elapsed < 100) return;
        log_->write(std::wstring(L"[ui] stage=") + stage + L" elapsed_ms=" + std::to_wstring(elapsed));
        start_ = GetTickCount64();
    }
};

} // namespace kiki::native

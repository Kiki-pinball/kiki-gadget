#pragma once

#include "platform/windows/PortableEnvironment.h"

namespace kiki::native {

// The outer message timer cannot distinguish a launch callback from other
// work on the same tick. Keep normal frames free of formatting and file I/O.
class UiStageTiming {
    SessionLog *log_;
    ULONGLONG start_ = GetTickCount64();
public:
    explicit UiStageTiming(SessionLog *log) : log_(log) {}
    void mark(const wchar_t *stage) {
        const auto now = GetTickCount64();
        const auto elapsed = now - start_;
        start_ = now;
        if (!log_ || elapsed < 100) return;
        log_->write(std::wstring(L"[ui] stage=") + stage + L" elapsed_ms=" + std::to_wstring(elapsed));
        start_ = GetTickCount64();
    }
};

} // namespace kiki::native

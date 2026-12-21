#pragma once

#include "../../core/ProductEdition.h"

#include <windows.h>
#include <string>
#include <vector>

namespace kiki::native::single_instance {

enum class Claim { Primary, Forwarded, Failed };
UINT activationMessage();
bool interactiveLaunch(const std::vector<std::wstring> &arguments);

// One UI per Windows user/session, shared by installed and portable copies.
// Keep this on the UI thread until final shutdown, including data cleanup.
class Guard {
public:
    explicit Guard(std::wstring scope = kiki::product::edition.instanceScope);
    ~Guard();
    Guard(const Guard &) = delete;
    Guard &operator=(const Guard &) = delete;
    Claim claim(std::wstring *error);
    bool attach(HWND window, std::wstring *error);
    void detach();
    HANDLE activationEvent() const { return event_; }

private:
    static void CALLBACK activationReady(void *context, BOOLEAN);
    std::wstring scope_, tag_;
    HANDLE mutex_ = nullptr, event_ = nullptr, wait_ = nullptr;
    HWND window_ = nullptr;
    bool owns_ = false;
};
}  // namespace kiki::native::single_instance

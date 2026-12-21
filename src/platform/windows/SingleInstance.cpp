#include "SingleInstance.h"
#include <sddl.h>
#include <utility>

namespace kiki::native::single_instance {
namespace {
bool fail(std::wstring *error, const wchar_t *message) {
    if (error) *error = std::wstring(message) + L" (Windows error " + std::to_wstring(GetLastError()) + L").";
    return false;
}
std::wstring userSid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD bytes = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    std::vector<unsigned char> buffer(bytes);
    const bool read = GetTokenInformation(token, TokenUser, buffer.data(), bytes, &bytes) != FALSE;
    CloseHandle(token);
    if (!read) return {};
    wchar_t *text = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &text)) return {};
    std::wstring result(text);
    LocalFree(text);
    return result;
}
}

UINT activationMessage() {
    static const UINT message = RegisterWindowMessageW(kiki::product::edition.activation);
    return message;
}

bool interactiveLaunch(const std::vector<std::wstring> &arguments) {
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const auto &argument = arguments[index];
        if (argument == L"--game" || argument == L"--sysroot" || argument == L"--state" ||
            argument == L"--profile" || argument == L"--runtime-library" || argument == L"--openh264" ||
            argument == L"--publisher-key" || argument == L"--replay-log") { ++index; continue; }
        if (argument == L"--help" || argument == L"-h" || argument == L"--build-info" ||
            argument == L"--diagnose" || argument == L"--headless" || argument == L"--extract" ||
            argument == L"--apply-product-update" || argument == L"--check-update" ||
            argument == L"--apply-update" || argument == L"--check-edition-update" ||
            argument == L"--apply-edition-update" || argument == L"--check-edition-support" ||
            argument == L"--install-edition-support" || argument.rfind(L"--check-update=", 0) == 0 ||
            argument.rfind(L"--apply-update=", 0) == 0) return false;
    }
    return true;
}

Guard::Guard(std::wstring scope) : scope_(std::move(scope)) {}
Guard::~Guard() {
    detach();
    if (owns_) ReleaseMutex(mutex_);
    if (mutex_) CloseHandle(mutex_);
    if (event_) CloseHandle(event_);
}

Claim Guard::claim(std::wstring *error) {
    const auto sid = userSid();
    if (sid.empty()) { fail(error, L"Could not identify the Windows user"); return Claim::Failed; }
    tag_ = L"Local\\" + scope_ + L"." + sid;
    // The same user can activate an elevated copy from an ordinary shortcut.
    // Only the activation event and mutex are shared; no commands or data cross.
    const auto permissions = L"D:P(A;;GA;;;SY)(A;;GA;;;" + sid + L")S:(ML;;NW;;;ME)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(permissions.c_str(), SDDL_REVISION_1,
                                                               &descriptor, nullptr)) {
        fail(error, L"Could not prepare Gadget instance permissions");
        return Claim::Failed;
    }
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
    event_ = CreateEventExW(&attributes, (tag_ + L".activate").c_str(), 0, EVENT_MODIFY_STATE | SYNCHRONIZE);
    if (event_)
        mutex_ = CreateMutexExW(&attributes, (tag_ + L".owner").c_str(), 0, MUTEX_MODIFY_STATE | SYNCHRONIZE);
    const DWORD creationError = GetLastError();
    LocalFree(descriptor);
    if (!event_ || !mutex_) {
        SetLastError(creationError);
        fail(error, L"Could not check whether Gadget is already open");
        return Claim::Failed;
    }
    const DWORD acquired = WaitForSingleObject(mutex_, 0);
    if (acquired == WAIT_OBJECT_0 || acquired == WAIT_ABANDONED) {
        owns_ = true;
        return Claim::Primary;
    }
    if (acquired != WAIT_TIMEOUT) {
        fail(error, L"Could not check Gadget's running instance");
        return Claim::Failed;
    }
    EnumWindows([](HWND window, LPARAM context) -> BOOL {
        const auto *tag = reinterpret_cast<const std::wstring *>(context);
        if (!GetPropW(window, tag->c_str())) return TRUE;
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process) AllowSetForegroundWindow(process);
        return FALSE;
    }, reinterpret_cast<LPARAM>(&tag_));
    if (!SetEvent(event_)) {
        fail(error, L"Could not activate the running Gadget");
        return Claim::Failed;
    }
    return Claim::Forwarded;
}

bool Guard::attach(HWND window, std::wstring *error) {
    if (!owns_ || !window || !activationMessage()) return fail(error, L"Could not register Gadget activation");
    window_ = window;
    if (!SetPropW(window_, tag_.c_str(), reinterpret_cast<HANDLE>(1)))
        return fail(error, L"Could not identify Gadget's window");
    if (!RegisterWaitForSingleObject(&wait_, event_, activationReady, this, INFINITE, WT_EXECUTEDEFAULT)) {
        RemovePropW(window_, tag_.c_str());
        return fail(error, L"Could not listen for another Gadget launch");
    }
    return true;
}

void CALLBACK Guard::activationReady(void *context, BOOLEAN) {
    auto *guard = static_cast<Guard *>(context);
    PostMessageW(guard->window_, activationMessage(), 0, 0);
}

void Guard::detach() {
    if (wait_) { UnregisterWaitEx(wait_, INVALID_HANDLE_VALUE); wait_ = nullptr; }
    if (window_ && IsWindow(window_)) RemovePropW(window_, tag_.c_str());
    window_ = nullptr;
}
}  // namespace kiki::native::single_instance

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeDebugEnvironment.h"

#include <windows.h>

#include <cstdlib>
#include <initializer_list>

namespace kiki::native {

void configureRuntimeDebugEnvironment(bool enabled) {
    const wchar_t *crtValue = enabled ? L"1" : L"";
    const wchar_t *windowsValue = enabled ? L"1" : nullptr;
    for (const wchar_t *name : {L"KIKI_LOG_NODEBUS", L"KIKI_LOG_PROGRESS",
                                L"KIKI_STDIO_TTY",
                                L"KIKI_SHIM_TERM_DUMP"}) {
        _wputenv_s(name, crtValue);
        SetEnvironmentVariableW(name, windowsValue);
    }
}

}  // namespace kiki::native

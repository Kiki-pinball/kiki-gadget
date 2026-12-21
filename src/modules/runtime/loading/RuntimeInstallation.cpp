#include "RuntimeInstallation.h"
#include "MachineLibraryNames.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

namespace kiki::native::runtime_installation {

Readiness inspect(const std::wstring &runtimePath) {
    Readiness result;
    result.directory = directoryOf(runtimePath);
    for (const wchar_t *name : {L"libEGL.dll", L"libGLESv2.dll"}) {
        if (!regularFile(joinPath(result.directory, name)))
            result.missingRequiredFiles.emplace_back(name);
    }
    return result;
}

Loadability probeRequiredGraphicsLibraries(const Readiness &readiness) {
    Loadability result;
    if (!readiness.ready()) return result;
    for (const wchar_t *name : {L"libGLESv2.dll", L"libEGL.dll"}) {
        const std::wstring path = joinPath(readiness.directory, name);
        SetLastError(ERROR_SUCCESS);
        HMODULE library = LoadLibraryExW(
            path.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (library) {
            FreeLibrary(library);
            continue;
        }
        result.failures.push_back(
            {name, windowsError(GetLastError())});
    }
    return result;
}

std::wstring missingFilesMessage(const Readiness &readiness) {
    std::wstring result;
    for (const std::wstring &name : readiness.missingRequiredFiles) {
        if (!result.empty()) result += L", ";
        result += name;
    }
    return result;
}

std::wstring loadFailuresMessage(const Loadability &loadability) {
    std::wstring result;
    for (const LibraryLoadFailure &failure : loadability.failures) {
        if (!result.empty()) result += L"; ";
        result += failure.fileName + L": " + failure.detail;
    }
    return result;
}

}  // namespace kiki::native::runtime_installation

#pragma once

#include <string>
#include <vector>

namespace kiki::native::runtime_installation {

struct Readiness {
    std::wstring directory;
    std::vector<std::wstring> missingRequiredFiles;

    bool ready() const { return missingRequiredFiles.empty(); }
};

struct LibraryLoadFailure {
    std::wstring fileName;
    std::wstring detail;
};

struct Loadability {
    std::vector<LibraryLoadFailure> failures;

    bool ready() const { return failures.empty(); }
};

Readiness inspect(const std::wstring &runtimePath);
Loadability probeRequiredGraphicsLibraries(const Readiness &readiness);
std::wstring missingFilesMessage(const Readiness &readiness);
std::wstring loadFailuresMessage(const Loadability &loadability);

}  // namespace kiki::native::runtime_installation

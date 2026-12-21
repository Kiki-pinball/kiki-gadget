#include "RadiumViewerLaunch.h"

#include <windows.h>
#include <shlobj.h>
#include <filesystem>

namespace kiki::native::radium_viewer {
namespace {

namespace fs = std::filesystem;

bool fail(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
    return false;
}

bool existingDirectory(const std::wstring &directory) {
    std::error_code error;
    return !directory.empty() && fs::path(directory).is_absolute() &&
           fs::is_directory(directory, error);
}

}  // namespace

std::wstring defaultDirectory() {
    PWSTR localAppData = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr,
                                   &localAppData)))
        return {};
    const auto directory = fs::path(localAppData) / L"Programs" /
                           L"Kiki Radium Viewer";
    CoTaskMemFree(localAppData);
    return directory.wstring();
}

bool validateDirectory(const std::wstring &directory, std::wstring *error) {
    if (error) error->clear();
    if (!existingDirectory(directory))
        return fail(error, L"The Radium Viewer folder does not exist:\r\n\r\n" +
                           directory);
    std::error_code packedError;
    if (fs::is_regular_file(fs::path(directory)/packagedExecutable,packedError)) {
        if (fs::is_directory(fs::path(directory)/L"_internal",packedError)) return true;
        return fail(error,L"The Radium Editor is missing its _internal support folder. Run its installer again.");
    }
    for (const auto *relative : {L"radium_viewer.py", L"radium_decode.py",
                                 L"venv\\Scripts\\pythonw.exe"}) {
        const auto component = fs::path(directory) / relative;
        std::error_code failure;
        if (!fs::is_regular_file(component, failure))
            return fail(error, L"The Radium Viewer installation is missing:\r\n\r\n" +
                               component.wstring() +
                               L"\r\n\r\nChoose the folder containing both viewer scripts and its venv folder.");
    }
    return true;
}

bool prepareLaunch(const std::wstring &directory, const std::wstring &gameRoot,
                   LaunchPlan *plan, std::wstring *error) {
    if (error) error->clear();
    if (!plan) return fail(error, L"The Radium Viewer launch destination is missing.");
    *plan = {};
    if (!existingDirectory(gameRoot))
        return fail(error, L"Choose an existing extracted ROM folder for this game first.");
    if (!validateDirectory(directory, error)) return false;
    const auto viewer = fs::path(directory).lexically_normal();
    std::error_code packedError;
    if (fs::is_regular_file(viewer/packagedExecutable,packedError)) {
        plan->executable=(viewer/packagedExecutable).wstring();
        plan->arguments={plan->executable,fs::path(gameRoot).lexically_normal().wstring()};
        return true;
    }
    plan->executable = (viewer / L"venv" / L"Scripts" / L"pythonw.exe").wstring();
    plan->arguments = {plan->executable, (viewer / L"radium_viewer.py").wstring(),
                       fs::path(gameRoot).lexically_normal().wstring()};
    return true;
}

}  // namespace kiki::native::radium_viewer

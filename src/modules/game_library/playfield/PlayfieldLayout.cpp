#include "PlayfieldLayout.h"

#include "PlayfieldLayoutSerialization.h"
#include "platform/windows/PortableEnvironment.h"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace kiki::game_library::playfield {

std::wstring metadataDirectory(const std::wstring &tableDirectory) {
    return kiki::native::joinPath(tableDirectory, L"kiki");
}

std::wstring imagePath(const std::wstring &tableDirectory) {
    return kiki::native::joinPath(metadataDirectory(tableDirectory),
                                  L"playfield.png");
}

std::wstring layoutPath(const std::wstring &tableDirectory) {
    return kiki::native::joinPath(metadataDirectory(tableDirectory),
                                  L"playfield.json");
}

bool loadForTable(const std::wstring &tableDirectory, Layout *layout,
                  std::wstring *sourcePath, std::wstring *error) {
    if (!layout) return false;
    *layout = {};
    if (sourcePath) sourcePath->clear();
    const std::wstring authored = layoutPath(tableDirectory);
    const std::wstring firmware = kiki::native::joinPath(
        metadataDirectory(tableDirectory), L"ui_profile_firmware.json");
    const std::wstring selected = kiki::native::regularFile(authored)
        ? authored
        : kiki::native::regularFile(firmware) ? firmware : L"";
    if (selected.empty()) {
        if (error) error->clear();
        return true;
    }
    if (!loadLayoutFile(selected, layout, error)) return false;
    if (sourcePath) *sourcePath = selected;
    return true;
}

bool saveForTable(const std::wstring &tableDirectory, const Layout &layout,
                  std::wstring *error) {
    std::error_code failure;
    const fs::path directory(metadataDirectory(tableDirectory));
    fs::create_directories(directory, failure);
    if (failure) {
        if (error)
            *error = L"Cannot create the table's kiki directory: " +
                     kiki::native::wide(failure.message());
        return false;
    }
    const fs::path destination(layoutPath(tableDirectory));
    const fs::path temporary = destination.wstring() + L".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
        if (error) *error = L"Cannot write " + temporary.wstring();
        return false;
    }
    writeLayoutJson(output, layout);
    output.close();
    if (!output) {
        if (error)
            *error = L"Could not finish writing " + temporary.wstring();
        fs::remove(temporary, failure);
        return false;
    }
    if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (error)
            *error = L"Cannot replace playfield.json: " +
                     kiki::native::windowsError(GetLastError());
        fs::remove(temporary, failure);
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::game_library::playfield

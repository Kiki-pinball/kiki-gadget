#pragma once

#include <string>

namespace kiki::gadget_app {

/* How a choosePath dialog opens. `startIn` is the folder the dialog lands
 * on (see modules/game_library/paths/NearbyFolder.h for how call sites pick
 * it); empty keeps whatever Windows remembers. A filter narrows a file
 * picker to the kind of file the action needs; "All files" is always
 * offered as well. */
struct PathPicker {
    std::wstring startIn;
    const wchar_t *filterLabel = nullptr;    // e.g. L"Visual Pinball tables"
    const wchar_t *filterPattern = nullptr;  // e.g. L"*.vpx"
};

inline PathPicker vpxTablePicker(std::wstring startIn) {
    return {std::move(startIn), L"Visual Pinball tables", L"*.vpx"};
}

inline PathPicker vpxExecutablePicker(std::wstring startIn) {
    return {std::move(startIn), L"Visual Pinball", L"VPinballX*.exe"};
}

inline PathPicker runtimeLibraryPicker(std::wstring startIn) {
    return {std::move(startIn), L"Kiki runtime", L"*.dll"};
}

/* Everything the importer accepts: a raw Stern SD image (.raw/.img/.iso),
 * a ZIP wrapping one, a self-contained ZIP or a legacy .kiki-rom package. */
inline PathPicker gameImagePicker(std::wstring startIn) {
    return {std::move(startIn), L"Table ZIPs, ROM sets, game images and packages",
            L"*.zip;*.raw;*.img;*.iso;*.kiki-rom"};
}

inline PathPicker folderPicker(std::wstring startIn) {
    return {std::move(startIn)};
}

}  // namespace kiki::gadget_app

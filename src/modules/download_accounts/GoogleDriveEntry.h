#pragma once
#include <string>

namespace kiki::native::google_drive {
struct DriveEntry {
    std::wstring id;
    std::wstring name;
    bool folder = false;
    // Windows leaf name; remote names remain labels and never become paths.
    std::wstring localName = {};
    std::wstring mimeType = {};
    std::string sha256 = {}; // Optional remote revision identity; never computed by listing local files.
};
}

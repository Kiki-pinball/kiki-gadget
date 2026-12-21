#pragma once

#include <filesystem>
#include <string>

namespace kiki::native::table_storage {

// Keep the plugin's table-relative ImagesPath/StatesPath usable by existing
// sidecars and by VPX launches made outside Gadget.
bool relocate(const std::filesystem::path &table, const wchar_t *kind,
              const std::filesystem::path &destination, bool existing,
              std::wstring *error, bool *unsupported = nullptr);
}

#pragma once

#include <string>
#include <vector>
#include <atomic>

namespace kiki::native::about {

/* The runtime and plugin libraries this Gadget actually works with. Either
 * path may be empty when setup has not chosen it yet. */
struct InstalledComponents {
    std::wstring runtimeLibrary;
    std::wstring pluginLibrary;
};

/* One line of the "What is installed" panel. `value` is what the panel
 * paints; `detail` is the full text the Copy button places on the clipboard
 * (a complete digest and path where the panel shows an abbreviation). */
struct ComponentRow {
    std::wstring label;
    std::wstring value;
    std::wstring detail;
};

/* Lowercase hexadecimal SHA-256 of a file, or "" when it cannot be read. */
std::wstring fileSha256Hex(const std::wstring &path,
                           const std::atomic<bool> *cancel = nullptr);

// Immediate rows for the first paint. No installed files are opened.
std::vector<ComponentRow> loadingComponentRows(const std::wstring &version,
                                               const InstalledComponents &installed);

/* The rows are computed when the About page opens: the Gadget version, the
 * digest of the plugin and runtime files found on disk (never a recorded
 * package name, which cannot tell a replaced DLL from the offered one). */
std::vector<ComponentRow> componentRows(const std::wstring &version,
                                        const InstalledComponents &installed,
                                        const std::atomic<bool> *cancel = nullptr);

/* The text the Copy button puts on the clipboard: one row per line. */
std::wstring clipboardText(const std::vector<ComponentRow> &rows);

}  // namespace kiki::native::about

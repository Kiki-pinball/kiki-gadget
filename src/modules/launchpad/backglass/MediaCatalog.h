#pragma once

#include "MediaInstallation.h"
#include <filesystem>

namespace kiki::native::backglass::media_installation {

// Only durable, non-secret identity is retained. Query credentials and fragments
// are never written to disk, including when importing old INI metadata.
Source stableSource(const Source &source);

class Catalog {
public:
    explicit Catalog(std::filesystem::path directory) : directory_(std::move(directory)) {}
    Source read(const std::wstring &media) const;
    bool contains(const std::wstring &media) const;
    bool record(const std::wstring &media, const Source &source, std::wstring *error = nullptr) const;
    bool forget(const std::wstring &media, std::wstring *error = nullptr) const;
    // A companion-file copy/move can carry identity only if its bytes match the
    // recorded source. INI files themselves never transport Gadget metadata.
    bool copyIdentity(const std::wstring &source, const std::wstring &destination,
                      std::wstring *error = nullptr) const;
private:
    Source readAs(const std::wstring &recorded, const std::wstring &actual) const;
    std::filesystem::path recordPath(const std::wstring &media) const;
    std::filesystem::path directory_;
};

// The application uses its central data folder; filesystem tests supply an
// isolated Catalog before calling the same installation services.
Catalog &catalog();

// Imports known Gadget metadata from both effective and overridden INIs before
// removing only those keys. Playback settings and unrelated bytes are preserved.
bool migrateLegacySources(const std::wstring &table, std::wstring *error = nullptr);

} // namespace kiki::native::backglass::media_installation

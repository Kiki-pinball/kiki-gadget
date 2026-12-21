#include "PlayfieldBundleLayouts.h"

#include "core/Json.h"
#include "modules/game_library/playfield/PlayfieldLayoutSerialization.h"

#include <cwctype>
#include <filesystem>

namespace kiki::native::playfield_bundles {
namespace {

namespace fs = std::filesystem;

bool holdsBundles(const fs::path &directory) {
    std::error_code failure;
    if (!fs::is_directory(directory, failure)) return false;
    for (const auto &entry : fs::directory_iterator(directory, failure))
        if (entry.is_directory() &&
            fs::is_regular_file(entry.path() / "source.json", failure))
            return true;
    return false;
}

namespace json = kiki::native::json;

std::wstring wideAscii(const std::string &text) {
    return std::wstring(text.begin(), text.end());
}

}  // namespace

std::wstring developerBundleRoot(const std::wstring &configuredRoot,
                                 const std::wstring &applicationDirectory) {
    const fs::path relative = fs::path("src") / "app" / "resources" / "playfields";
    {
        const std::wstring &root = configuredRoot;
        if (!root.empty() && holdsBundles(fs::path(root) / relative))
            return (fs::path(root) / relative).wstring();
    }
    {
        fs::path directory(applicationDirectory);
        for (int level = 0; level < 8 && !directory.empty(); ++level) {
            if (holdsBundles(directory / relative))
                return (directory / relative).wstring();
            const fs::path parent = directory.parent_path();
            if (parent == directory) break;
            directory = parent;
        }
    }
    return {};
}

std::string modelForProfile(std::wstring_view profileId) {
    const std::size_t slash = profileId.find(L'/');
    if (slash == std::wstring_view::npos || slash == 0) return {};
    std::string model;
    for (wchar_t character : profileId.substr(0, slash)) {
        if (character > 0x7f) return {};
        model.push_back(static_cast<char>(std::towupper(character)));
    }
    return model;
}

bool loadLayoutForProfile(const Provider &provider, std::wstring_view profileId,
                          game_library::playfield::Layout *layout,
                          std::wstring *profile, std::wstring *error,
                          std::string *platform) {
    if (profile) profile->clear();
    if (platform) platform->clear();
    if (error) error->clear();
    const std::string model = modelForProfile(profileId);
    std::string layoutBytes;
    if (!layout || model.empty() ||
        !provider.read(model, "layout.json", &layoutBytes))
        return false;
    if (!game_library::playfield::loadLayoutText(layoutBytes, layout, error)) {
        if (error && error->empty())
            *error = L"The built-in playfield layout for " +
                     wideAscii(model) + L" is unreadable.";
        return false;
    }
    std::string inventoryBytes;
    if (provider.read(model, "inventory.json", &inventoryBytes))
        game_library::playfield::remapLayoutToManualIds(layout, inventoryBytes);
    std::string sourceBytes;
    json::Value source;
    if (provider.read(model, "source.json", &sourceBytes) &&
        json::parse(sourceBytes, &source, nullptr, 1u * 1024 * 1024) &&
        source.isObject()) {
        if (const json::Value *id = source.find("profile_id");
            id && id->isString() && profile)
            *profile = wideAscii(id->string());
        if (const json::Value *named = source.find("platform");
            named && named->isString() && platform)
            *platform = named->string();
    }
    if (profile && profile->empty()) *profile = std::wstring(profileId);
    return true;
}

std::optional<std::string> playfieldArtworkForProfile(
    const Provider &provider, std::wstring_view profileId) {
    const std::string model = modelForProfile(profileId);
    if (model.empty()) return std::nullopt;
    return Store(&provider, L"").artworkBytes(model, 0);
}

std::optional<std::string> overlayArtworkForProfile(
    const Provider &provider, std::wstring_view profileId, int overlayIndex) {
    const std::string model = modelForProfile(profileId);
    if (model.empty() || overlayIndex < 0) return std::nullopt;
    return Store(&provider, L"").artworkBytes(model, overlayIndex);
}

}  // namespace kiki::native::playfield_bundles

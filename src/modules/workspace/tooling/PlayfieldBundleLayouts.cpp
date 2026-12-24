#include "PlayfieldBundleLayouts.h"

#include "core/Json.h"
#include "modules/game_library/playfield/PlayfieldLayoutSerialization.h"
#include <TargetPlatforms.h>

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
    // Inspected games can identify the model before a runtime profile exists.
    std::string model;
    for (wchar_t character : profileId.substr(0, slash)) {
        if (character > 0x7f ||
            (!std::iswalnum(character) && character != L'_' && character != L'-')) return {};
        model.push_back(static_cast<char>(std::towupper(character)));
    }
    return model;
}

std::string modelForGame(std::wstring_view identity, std::wstring_view platform,
                         const rom_launch::ProfileInventory &catalog) {
    const auto id = modelForProfile(identity);
    if (id.empty()) return {};
    if (!platform.empty() && platform == card::additional.label) {
        const auto alias = card::additionalPlayfield(id);
        if (!alias.empty()) return std::string(alias);
    }
    const auto equalsId = [&](std::wstring_view value) {
        if (value.size() != id.size()) return false;
        for (size_t i = 0; i < value.size(); ++i)
            if (std::towupper(value[i]) != static_cast<unsigned char>(id[i])) return false;
        return true;
    };
    std::string match;
    bool ambiguous = false;
    for (const auto &entry : catalog) {
        if (!platform.empty() && !entry.platform.empty() && entry.platform != platform) continue;
        const auto profile = std::wstring_view(entry.profileId);
        if (equalsId(profile.substr(0, profile.find(L'/')))) return id;
        if (!equalsId(entry.gameDirectory)) continue;
        const auto model = modelForProfile(profile);
        if (model.empty()) continue;
        if (!match.empty() && match != model) ambiguous = true;
        match = model;
    }
    if (ambiguous) return {};
    if (!match.empty()) return match;
    // Known SPIKE 2 directory aliases also work without an installed runtime.
    // Keep this list limited to directories different from the model ID.
    if (platform == L"spike2") {
        static constexpr std::pair<std::string_view, const char *> aliases[] = {
            {"AEROSMITH", "AEROSMITH_PRO"}, {"BATMAN", "BATMAN_66"},
            {"BEATLES", "BEATLES_DIAMOND"}, {"GUARDIANS", "GUARDIANS_PRO"},
            {"MANDO_LE", "MANDALORIAN_LE"}, {"MANDO_PRO", "MANDALORIAN_PRO"},
            {"METALLICA_SPIKE", "METALLICA_REMASTERED_LE"},
            {"STRANGER_THINGS", "STRANGER_THINGS_PRO"},
            {"TURTLES_LE", "TMNT_LE"}, {"TURTLES_PRO", "TMNT_PRO"}
        };
        for (const auto &[directory, model] : aliases)
            if (id == directory) return model;
    }
    return id;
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

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperInstall.h"
#include "TopperMedia.h"
#include "core/Json.h"

#include "BackglassInstall.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <array>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <fstream>

/* The image half of the topper installer: `<INI stem>.topper-image.<ext>`
 * behind `[Plugin.Kiki] TopperImage=`, plus the library companion INI whose
 * screen placement travels with an image. Split from TopperInstall.cpp so
 * each media type owns only its validation and settings. TopperMedia owns
 * shared naming, file placement, references, and removal. */
namespace fs = std::filesystem;

namespace kiki::native::backglass {
namespace {

constexpr std::array<std::wstring_view, 4> kImageExtensions{
    L"png", L"jpg", L"jpeg", L"webp"};

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring loweredExtension(const std::wstring &path) {
    std::wstring extension = fs::path(path).extension().wstring();
    if (!extension.empty() && extension.front() == L'.') extension.erase(0, 1);
    for (wchar_t &character : extension)
        character = static_cast<wchar_t>(std::towlower(character));
    return extension;
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' ||
                             text.back() == '\r'))
        text.remove_suffix(1);
    return text;
}

bool sameKey(std::string_view line, std::string_view key) {
    if (line.size() != key.size()) return false;
    for (std::size_t index = 0; index < key.size(); ++index)
        if (std::tolower(static_cast<unsigned char>(line[index])) !=
            std::tolower(static_cast<unsigned char>(key[index])))
            return false;
    return true;
}

/* Values are plain ASCII numbers ("442,125,115,185", "90"); a stray
 * non-ASCII byte widens as-is rather than failing the install. */
std::wstring widened(std::string_view value) {
    return std::wstring(value.begin(), value.end());
}

}  // namespace

TopperCompanionSettings topperCompanionSettings(std::string_view iniText) {
    TopperCompanionSettings settings;
    if (iniText.substr(0, 3) == "\xEF\xBB\xBF") iniText.remove_prefix(3);
    bool inPluginKiki = false;
    while (!iniText.empty()) {
        const std::size_t newline = iniText.find('\n');
        std::string_view line = trimmed(iniText.substr(0, newline));
        iniText.remove_prefix(
            newline == std::string_view::npos ? iniText.size() : newline + 1);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') {
            inPluginKiki = sameKey(line, "[Plugin.Kiki]");
            continue;
        }
        if (!inPluginKiki) continue;
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) continue;
        const std::string_view key = trimmed(line.substr(0, equals));
        const std::string_view value = trimmed(line.substr(equals + 1));
        if (sameKey(key, "TopperScreenRect"))
            settings.screenRect = widened(value);
        else if (sameKey(key, "TopperScreenRotation"))
            settings.screenRotation = widened(value);
    }
    return settings;
}

std::wstring topperImagePathFor(const std::wstring &tablePath,
                                const std::wstring &extension, bool folderNamed) {
    return topper_media::destination(tablePath, topper_media::Kind::Image, extension, folderNamed);
}

bool topperImageInstalled(const std::wstring &tablePath,
                          std::wstring *installedPath) {
    const auto path = topper_media::existing(tablePath, topper_media::Kind::Image);
    if (installedPath) *installedPath = path;
    return !path.empty();
}

bool installTopperImage(const std::wstring &sourceFile,
                        const std::wstring &tablePath,
                        std::string_view companionIniText,
                        std::wstring *installedPath,
                        std::wstring *error, bool folderNamed,
                        const topper_media::Source &origin) {
    if (installedPath) installedPath->clear();
    if (sourceFile.empty() || !regularFile(sourceFile)) {
        setError(error, L"The topper image source file is missing.");
        return false;
    }
    if (tablePath.empty() || !regularFile(tablePath)) {
        setError(error, L"The table file is missing: " + tablePath);
        return false;
    }
    const std::wstring extension = loweredExtension(sourceFile);
    bool decodable = false;
    for (std::wstring_view accepted : kImageExtensions)
        decodable = decodable || extension == accepted;
    if (!decodable) {
        setError(error, L"The Kiki plugin shows PNG, JPG or WebP topper "
                        L"images; this file is neither.");
        return false;
    }
    if (!topper_media::install(sourceFile, tablePath, topper_media::Kind::Image,
                              extension, folderNamed, installedPath, error, origin)) return false;
    const std::wstring ini = topper_media::iniPath(tablePath, folderNamed);
    /* Only the keys the companion actually carries; an absent key leaves
     * the plugin's default (or the user's own value) untouched. */
    const TopperCompanionSettings settings =
        topperCompanionSettings(companionIniText);
    if (!settings.screenRect.empty() &&
        !maintenance::setIniValue(ini, L"Plugin.Kiki", L"TopperScreenRect",
                                  settings.screenRect, error))
        return false;
    if (!settings.screenRotation.empty() &&
        !maintenance::setIniValue(ini, L"Plugin.Kiki", L"TopperScreenRotation",
                                  settings.screenRotation, error))
        return false;
    if (error) error->clear();
    return true;
}

bool staticTopperImageInstalled(const std::wstring &tablePath) {
    if (!topperImageInstalled(tablePath)) return false;
    const auto origin = topper_media::source(tablePath, topper_media::Kind::Image);
    return !origin.download.empty() && origin.row.compare(0, 6, L"drive:") != 0;
}

bool exportStaticTopperImage(const std::wstring &tablePath, const std::wstring &layoutPath,
                            std::wstring *error) {
    const auto image = topper_media::existing(tablePath, topper_media::Kind::Image);
    if (image.empty()) {
        setError(error, L"The downloaded topper image is missing.");
        return false;
    }
    const fs::path output(layoutPath);
    std::error_code failure;
    fs::create_directories(output.parent_path(), failure);
    const auto temporary = output.wstring() + L".tmp";
    const json::Value document(json::Value::Object{
        {"version", json::Value(json::Number{"1"})},
        {"image", json::Value(utf8(fs::absolute(fs::path(image)).wstring()))},
        {"lamps", json::Value(json::Value::Array{})}});
    std::ofstream stream(fs::path(temporary), std::ios::binary | std::ios::trunc);
    stream << json::encode(document);
    stream.close();
    if (failure || !stream || !MoveFileExW(temporary.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temporary.c_str());
        setError(error, L"Could not prepare the static topper image.");
        return false;
    }
    if (error) error->clear();
    return true;
}

bool removeTopperImage(const std::wstring &tablePath, std::wstring *error) {
    return topper_media::remove(tablePath, topper_media::Kind::Image, error);
}

}  // namespace kiki::native::backglass

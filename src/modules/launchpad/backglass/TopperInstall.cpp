#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperInstall.h"
#include "TopperMedia.h"

#include "BackglassInstall.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <cwctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::backglass {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring lowered(std::wstring text) {
    for (wchar_t &character : text)
        character = static_cast<wchar_t>(std::towlower(character));
    return text;
}

}  // namespace

std::wstring topperVideoPathFor(const std::wstring &tablePath,
                                const std::wstring &extension, bool folderNamed) {
    return topper_media::destination(tablePath, topper_media::Kind::Video, extension, folderNamed);
}

bool topperInstalled(const std::wstring &tablePath,
                     std::wstring *installedPath) {
    const auto path = topper_media::existing(tablePath, topper_media::Kind::Video);
    if (installedPath) *installedPath = path;
    return !path.empty();
}

bool installTopperVideo(const std::wstring &sourceFile,
                        const std::wstring &tablePath,
                        std::wstring *installedPath,
                        std::wstring *error, bool folderNamed,
                        const topper_media::Source &origin) {
    if (installedPath) installedPath->clear();
    if (sourceFile.empty() || !regularFile(sourceFile)) {
        setError(error, L"The topper video source file is missing.");
        return false;
    }
    if (tablePath.empty() || !regularFile(tablePath)) {
        setError(error, L"The table file is missing: " + tablePath);
        return false;
    }
    if (!validateTopperMp4(sourceFile, error)) return false;
    std::wstring extension = lowered(fs::path(sourceFile)
                                         .extension().wstring());
    if (!extension.empty() && extension.front() == L'.')
        extension.erase(0, 1);
    if (extension.empty()) extension = L"mp4";
    return topper_media::install(sourceFile, tablePath, topper_media::Kind::Video,
                                 extension, folderNamed, installedPath, error, origin);
}

bool removeTopperVideo(const std::wstring &tablePath, std::wstring *error) {
    return topper_media::remove(tablePath, topper_media::Kind::Video, error);
}

bool recordTopperVideoSource(const std::wstring &tablePath,
                             const std::wstring &url, std::wstring *error) {
    return topper_media::recordSource(tablePath, topper_media::Kind::Video, {url, {}}, error);
}

std::wstring topperVideoSource(const std::wstring &tablePath) {
    return topper_media::source(tablePath, topper_media::Kind::Video).download;
}

}  // namespace kiki::native::backglass

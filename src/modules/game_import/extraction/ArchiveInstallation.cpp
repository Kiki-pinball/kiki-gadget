#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "RomSetInstallation.h"
#include "RomSetStage.h"
#include "../archive/rom_set/RomSet.h"
#include "../archive/rom_bundle/RomBundleDetail.h"
#include "../archive/zip/ZipDetail.h"
#include "../package/SidxIdentity.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string_view>

namespace kiki::native::rom_set_install {
namespace {
using stage::setError;
using zip::detail::Member;
using zip::detail::Reader;
namespace fs = std::filesystem;

bool fail(std::wstring *error, const std::wstring &message) {
    setError(error, message);
    return false;
}

constexpr auto unsupportedArchive = L"This package needs a card format unavailable in this build.";

bool nameFor(Result *identity, std::wstring *error) {
    return !identity->setName.empty() || rom_set::installationName(identity->gameDirectory, identity->gameId, identity->version, &identity->setName) ||
        fail(error, L"No ROM set name is registered for this game and version.");
}

}  // namespace

bool archiveSource(const std::wstring &path, Result *identity, std::wstring *error) {
    if (!identity) return false;
    *identity = {};
    if (rom_bundle::isPackagePath(path)) {
        return fail(error, unsupportedArchive);
    } else if (_wcsicmp(std::filesystem::path(path).extension().c_str(), L".zip") != 0 ||
               !stage::identifySet(path, identity, error)) return false;
    return nameFor(identity, error);
}

bool installFromArchive(const std::wstring &source, const std::wstring &imagesDirectory, Result *result,
                        std::wstring *error, const extract::ProgressCallback &progress,
                        const MemberTransfer *member, const std::wstring &librarySource) {
    if (error) error->clear();
    if (result) *result = {};
    const bool legacy = rom_bundle::isPackagePath(source);
    if (!legacy && !member)
        return installPreparedSet(source, imagesDirectory, result, error, progress, {}, librarySource);
    return fail(error, unsupportedArchive);
}
}  // namespace kiki::native::rom_set_install

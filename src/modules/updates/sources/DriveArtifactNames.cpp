#include "DriveArtifactDetail.h"

#include <limits>

namespace kiki::native::drive_artifact {

std::vector<std::uint64_t> visualPinballVersion(std::string_view name) {
    constexpr std::string_view suffix = "-windows-x64-Release.zip";
    std::string_view middle;
    if (!detail::between(name, "VPinballX-10.9.", suffix, &middle) &&
        !detail::between(name, "VPinballX_BGFX-10.9.", suffix, &middle))
        return {};
    const auto patchEnd = middle.find('-');
    if (patchEnd == std::string_view::npos) return {};
    std::uint64_t patch = 0, revision = 0;
    if (!detail::unsignedNumber(middle.substr(0, patchEnd), &patch)) return {};
    middle.remove_prefix(patchEnd + 1);
    const auto buildEnd = middle.find('-');
    if (buildEnd == std::string_view::npos ||
        !detail::unsignedNumber(middle.substr(0, buildEnd), &revision) ||
        !detail::validShortCommit(middle.substr(buildEnd + 1)) ||
        patch > 65535 || revision > 65535) return {};
    return {10, 9, patch, revision};
}

namespace detail {
namespace {

bool parseKikiVpxSupport(std::string_view name, Candidate *candidate) {
    constexpr std::string_view prefix =
        "kiki-vpx-plugin-windows-mingw-x64-";
    constexpr std::string_view suffix = ".zip";
    std::string_view middle;
    if (!between(name, prefix, suffix, &middle)) return false;
    const size_t separator = middle.rfind('-');
    if (separator == std::string_view::npos || separator == 0 ||
        !validShortCommit(middle.substr(separator + 1)))
        return false;
    std::uint64_t revision = 0;
    if (unsignedNumber(middle.substr(0, separator), &revision)) {
        candidate->version = {revision};
    } else if (validShortCommit(middle.substr(0, separator))) {
        candidate->version = {std::numeric_limits<std::uint64_t>::max()};
    } else {
        return false;
    }
    candidate->versionLabel = std::wstring(middle.begin(), middle.end());
    return true;
}

bool parseVisualPinball(std::string_view name, Candidate *candidate) {
    candidate->version = visualPinballVersion(name);
    if (candidate->version.empty()) return false;
    candidate->versionLabel = L"10.9." + std::to_wstring(candidate->version[2]) +
                              L"." + std::to_wstring(candidate->version[3]);
    return true;
}

bool parseDeadpool(std::string_view name, Candidate *candidate) {
    std::string_view stem;
    if (!between(name, "", ".vpx", &stem) ||
        !containsEveryAscii(stem, {"deadpool", "kiki"}))
        return false;
    std::string_view versionText;
    if (!versionAfterMarker(stem, &candidate->version, &versionText))
        return false;
    candidate->versionLabel =
        std::wstring(versionText.begin(), versionText.end());
    return true;
}


}  // namespace

bool parseName(std::string_view name, Family family, Candidate *candidate) {
    switch (family) {
        case Family::KikiVpxSupport:
            return parseKikiVpxSupport(name, candidate);
        case Family::VisualPinball:
            return parseVisualPinball(name, candidate);
        case Family::DeadpoolTable:
            return parseDeadpool(name, candidate);
    }
    return false;
}

const wchar_t *expectedName(Family family) {
    switch (family) {
        case Family::KikiVpxSupport:
            return L"kiki-vpx-plugin-windows-mingw-x64-<revision-or-commit>-<commit>.zip";
        case Family::VisualPinball:
            return L"VPinballX-10.9.<patch>-<revision>-<commit>-windows-x64-Release.zip "
                   L"(the VPinballX_BGFX- prefix is also supported)";
        case Family::DeadpoolTable:
            return L"Deadpool-Kiki-v<version>.vpx";
    }
    return L"a recognized package";
}

std::wstring widenAscii(std::string_view value) {
    return std::wstring(value.begin(), value.end());
}

}  // namespace detail
}  // namespace kiki::native::drive_artifact

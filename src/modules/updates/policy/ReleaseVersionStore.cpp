#define WIN32_LEAN_AND_MEAN
#include "ReleaseVersionStore.h"

#include "ReleaseVersionGuard.h"

#include <windows.h>

#include <iterator>

namespace kiki::native::update_policy {
namespace {

constexpr wchar_t kSection[] = L"updates";
constexpr wchar_t kHighestAcceptedKey[] = L"highest_accepted_release_version";

}  // namespace

std::wstring loadHighestAcceptedReleaseVersion(
    const std::wstring &configFile) {
    // Valid release versions are at most 32 characters. Anything longer is
    // damage: a truncated value could still parse, as a version that was
    // never accepted, so it counts as no mark at all.
    wchar_t buffer[64]{};
    const DWORD length = GetPrivateProfileStringW(
        kSection, kHighestAcceptedKey, L"", buffer,
        static_cast<DWORD>(std::size(buffer)), configFile.c_str());
    if (length > 32) return {};
    return std::wstring(buffer, length);
}

bool recordAcceptedReleaseVersion(const std::wstring &configFile,
                                  const std::wstring &acceptedVersion,
                                  std::wstring *error) {
    if (error) error->clear();
    if (!raisesHighWaterMark(loadHighestAcceptedReleaseVersion(configFile),
                             acceptedVersion))
        return false;
    if (WritePrivateProfileStringW(kSection, kHighestAcceptedKey,
                                   acceptedVersion.c_str(),
                                   configFile.c_str()))
        return true;
    if (error)
        *error = L"Cannot save the accepted update release version: "
                 L"Windows error " + std::to_wstring(GetLastError()) + L".";
    return false;
}

}  // namespace kiki::native::update_policy

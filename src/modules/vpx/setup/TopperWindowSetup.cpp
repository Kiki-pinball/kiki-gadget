#include "TopperWindowSetup.h"

#include "modules/updates/installation/FrontendMaintenance.h"

namespace kiki::native::vpxsetup {
namespace {

constexpr wchar_t kSection[] = L"Topper";

bool seedIfBlank(const std::wstring &iniPath, const wchar_t *key,
                 const wchar_t *value, std::wstring *error) {
    if (!maintenance::readIniValue(iniPath, kSection, key).empty())
        return true;
    return maintenance::setIniValue(iniPath, kSection, key, value, error);
}

}  // namespace

bool topperWindowEnabled(const std::wstring &vpxIniPath) {
    const std::wstring mode =
        maintenance::readIniValue(vpxIniPath, kSection, L"TopperOutput");
    return !mode.empty() && mode != L"0";
}

bool enableTopperWindow(const std::wstring &vpxIniPath, std::wstring *error) {
    if (!topperWindowEnabled(vpxIniPath) &&
        !maintenance::setIniValue(vpxIniPath, kSection, L"TopperOutput", L"1",
                                  error))
        return false;
    /* VPX's own defaults for a first-time window; a user-chosen geometry
     * stays untouched because only blank keys are seeded. */
    return seedIfBlank(vpxIniPath, L"TopperWndX", L"40", error) &&
           seedIfBlank(vpxIniPath, L"TopperWndY", L"40", error) &&
           seedIfBlank(vpxIniPath, L"TopperWidth", L"1050", error) &&
           seedIfBlank(vpxIniPath, L"TopperHeight", L"400", error);
}

bool disableTopperWindow(const std::wstring &vpxIniPath, std::wstring *error) {
    return maintenance::setIniValue(vpxIniPath, kSection, L"TopperOutput",
                                    L"0", error);
}

}  // namespace kiki::native::vpxsetup

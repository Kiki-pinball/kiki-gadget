/* String-valued sidecar INI settings (for example [Plugin.Kiki]
 * TopperVideo=<file name>), sharing the format-preserving machinery of the
 * boolean editor so both leave the user's file byte-identical outside the
 * one edited line. */

#include "FrontendMaintenance.h"

#include "IniFileDetail.h"

#include <string>

namespace kiki::native::maintenance {

std::wstring readIniValue(const std::wstring &path, const std::wstring &section,
                          const std::wstring &key) {
    std::string bytes;
    if (!detail::readSmallFile(path, &bytes, nullptr)) return {};
    const detail::IniLocation found =
        detail::locate(bytes, utf8(section), utf8(key));
    return found.keyStart == std::string::npos ? std::wstring()
                                               : wide(found.rawValue);
}

bool setIniValue(const std::wstring &path, const std::wstring &section,
                 const std::wstring &key, const std::wstring &value,
                 std::wstring *error) {
    if (value.find_first_of(L"\r\n") != std::wstring::npos) {
        detail::setError(error,
                         L"An INI value cannot contain a line break.");
        return false;
    }
    std::string bytes;
    /* A missing sidecar is created; an unreadable or UTF-16 one is refused
     * with the reader's own explanation. */
    if (regularFile(path)) {
        if (!detail::readSmallFile(path, &bytes, error)) return false;
    }
    const std::string narrowSection = utf8(section);
    const std::string narrowKey = utf8(key);
    const std::string narrowValue = utf8(value);
    const detail::IniLocation found =
        detail::locate(bytes, narrowSection, narrowKey);
    if (found.keyLines.size() == 1 && found.rawValue == narrowValue) {
        if (error) error->clear();
        return true;
    }
    const std::string newline = detail::newlineOf(bytes);
    /* An empty value still writes "Key =": the setting stays visible and
     * explicitly blank rather than silently disappearing. */
    std::string setting = narrowKey + " =";
    if (!narrowValue.empty()) setting += " " + narrowValue;
    setting += newline;
    detail::spliceSetting(&bytes, found, narrowSection, setting, newline);
    if (!detail::writeReplacement(path, bytes, error)) return false;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::maintenance

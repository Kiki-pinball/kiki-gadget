#include "FrontendMaintenance.h"

#include "IniFileDetail.h"

#include <cstdlib>
#include <string>
#include <string_view>

namespace kiki::native::maintenance {
namespace {

/* VPX boolean semantics: a number counts by its value, otherwise a word
 * enables. An inline comment after the value does not belong to it. */
bool truthy(std::string_view raw) {
    std::string_view value = raw;
    const size_t comment = value.find_first_of(";#");
    if (comment != std::string_view::npos)
        value = detail::trim(value.substr(0, comment));
    const std::string normalized = detail::lower(std::string(value));
    char *end = nullptr;
    const long number = std::strtol(normalized.c_str(), &end, 10);
    if (end && *end == '\0' && end != normalized.c_str()) return number != 0;
    return normalized == "true" || normalized == "yes" ||
           normalized == "on" || normalized == "enable";
}

}  // namespace

bool readIniBoolean(const std::wstring &path, const std::string &section,
                    const std::string &key, bool fallback) {
    std::string bytes;
    if (!detail::readSmallFile(path, &bytes, nullptr)) return fallback;
    const detail::IniLocation found = detail::locate(bytes, section, key);
    return found.keyStart == std::string::npos ? fallback
                                               : truthy(found.rawValue);
}

bool setIniBoolean(const std::wstring &path, const std::string &section,
                   const std::string &key, bool enabled,
                   std::wstring *error) {
    std::string bytes;
    if (!detail::readSmallFile(path, &bytes, error)) return false;
    const detail::IniLocation found = detail::locate(bytes, section, key);
    if (found.keyLines.size() == 1 && truthy(found.rawValue) == enabled) {
        if (error) error->clear();
        return true;
    }
    const std::string newline = detail::newlineOf(bytes);
    const std::string setting = key + " = " + (enabled ? "1" : "0") + newline;
    detail::spliceSetting(&bytes, found, section, setting, newline);
    if (!detail::writeReplacement(path, bytes, error)) return false;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::maintenance

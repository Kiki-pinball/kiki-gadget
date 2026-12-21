#include "EditionPackage.h"
#include "modules/updates/policy/ReleaseVersion.h"

namespace kiki::native::edition_package {

std::wstring packageName(const std::string &prefix, const std::string &version) {
    const auto name = prefix + "v" + version + "-x64.zip";
    return {name.begin(), name.end()};
}

bool releaseVersion(const std::string &version) {
    if (version.empty() || version.size() > 32 ||
        !update_policy::parseReleaseVersion(std::string_view(version), nullptr)) return false;
    const auto core = version.substr(0, version.find('-'));
    size_t numbers = 0, begin = 0;
    for (;;) {
        const auto end = core.find('.', begin);
        const auto part = core.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
        if (part.empty() || part.size() > 5 || (part.size() > 1 && part.front() == '0') ||
            std::stoul(part) > 65535) return false;
        ++numbers;
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return numbers >= 2 && numbers <= 4;
}

Choice newest(const std::vector<File> &files, const std::string &prefix, Package *package) {
    using update_policy::VersionOrder;
    constexpr std::wstring_view suffix = L"-x64.zip";
    const std::string start = prefix + "v";
    const std::wstring lead(start.begin(), start.end());
    Package best;
    update_policy::ReleaseVersion bestVersion;
    bool duplicate = false;
    for (const auto &file : files) {
        const auto &name = file.name;
        if (prefix.empty() || file.folder || file.id.empty() || name.size() <= lead.size() + suffix.size() ||
            name.compare(0, lead.size(), lead) != 0 ||
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
        const auto text = name.substr(lead.size(), name.size() - lead.size() - suffix.size());
        if (text.size() > 32 || text.find_first_not_of(
                L"0123456789.-abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::wstring::npos)
            continue;
        const std::string version(text.begin(), text.end());
        update_policy::ReleaseVersion parsed;
        if (!releaseVersion(version) || !update_policy::parseReleaseVersion(std::string_view(version), &parsed))
            continue;
        const auto order = best.id.empty() ? VersionOrder::Higher
                                           : update_policy::compareReleaseVersions(parsed, bestVersion);
        if (order == VersionOrder::Equal) duplicate = true;
        if (order != VersionOrder::Higher) continue;
        best = {file.id, name, version, file.sha256};
        bestVersion = parsed;
        duplicate = false;
    }
    if (package) *package = {};
    if (best.id.empty()) return Choice::None;
    if (duplicate) return Choice::Ambiguous;
    if (package) *package = best;
    return Choice::Found;
}

Choice exact(const std::vector<File> &files, const std::string &prefix, const std::string &version, Package *package) {
    if (package) *package = {};
    if (prefix.empty() || !releaseVersion(version)) return Choice::None;
    const auto name = packageName(prefix, version);
    Package found;
    size_t count = 0;
    for (const auto &file : files) {
        if (file.folder || file.id.empty() || file.name != name) continue;
        found = {file.id, file.name, version, file.sha256};
        ++count;
    }
    if (!count) return Choice::None;
    if (count > 1) return Choice::Ambiguous;
    if (package) *package = found;
    return Choice::Found;
}

}  // namespace kiki::native::edition_package

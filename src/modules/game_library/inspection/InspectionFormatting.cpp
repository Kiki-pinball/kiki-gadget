#include "RootInspection.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <string_view>
#include <utility>

namespace kiki::native::inspect {
namespace {

std::string jsonEscape(std::string_view value) {
    std::string output;
    for (unsigned char c : value) {
        switch (c) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (c < 0x20) {
                    static constexpr char digits[] = "0123456789abcdef";
                    output += "\\u00";
                    output.push_back(digits[c >> 4]);
                    output.push_back(digits[c & 15]);
                } else output.push_back(static_cast<char>(c));
        }
    }
    return output;
}

std::string jsonString(std::string_view value) {
    return "\"" + jsonEscape(value) + "\"";
}

std::string issueJson(const Issue &value) {
    std::string output = "{\"code\":" + jsonString(value.code) +
        ",\"message\":" + jsonString(value.message);
    if (!value.path.empty()) output += ",\"path\":" + jsonString(value.path);
    output += ",\"severity\":" + jsonString(value.severity) + "}";
    return output;
}

std::string issuesJson(const std::vector<Issue> &issues) {
    std::string output = "[";
    for (size_t index = 0; index < issues.size(); ++index) {
        if (index) output += ',';
        output += issueJson(issues[index]);
    }
    return output + "]";
}

std::string identityJson(const Identity &identity) {
    std::vector<std::pair<const char *, const std::string *>> fields{
        {"game_id", &identity.gameId}, {"sidx", &identity.sidx},
        {"title_dir", &identity.titleDirectory}, {"version", &identity.version},
        {"version_slug", &identity.versionSlug}};
    std::string output = "{";
    bool first = true;
    for (const auto &[name, value] : fields) {
        if (value->empty()) continue;
        if (!first) output += ',';
        first = false;
        output += jsonString(name) + ":" + jsonString(*value);
    }
    return output + "}";
}

std::string runtimeJson(const Runtime &runtime) {
    std::vector<std::pair<const char *, const std::string *>> fields{
        {"game_binary", &runtime.gameBinary}, {"game_sha256", &runtime.gameSha256},
        {"guest_abi", &runtime.guestAbi}, {"interpreter", &runtime.interpreter},
        {"loader", &runtime.loader}, {"platform", &runtime.platform}};
    std::string output = "{";
    bool first = true;
    for (const auto &[name, value] : fields) {
        if (value->empty()) continue;
        if (!first) output += ',';
        first = false;
        output += jsonString(name) + ":" + jsonString(*value);
    }
    return output + "}";
}

std::wstring issueText(const Issue &value) {
    std::wstring line = wide(value.code) + L": " + wide(value.message);
    if (!value.path.empty()) line += L" (" + wide(value.path) + L")";
    return line + L"\r\n";
}

}  // namespace

std::string rootJson(const RootReport &report) {
    std::string output = "{\"identity\":" + identityJson(report.identity) +
        ",\"issues\":" + issuesJson(report.issues) +
        ",\"kind\":" + jsonString(report.kind) +
        ",\"layout_status\":" + jsonString(report.layoutStatus) +
        ",\"path\":" + jsonString(utf8(report.path)) +
        ",\"runtime\":" + runtimeJson(report.runtime) +
        ",\"schema\":\"kiki-root-inspection/v2\"";
    if (!report.candidateRoot.empty())
        output += ",\"candidate_root\":" + jsonString(utf8(report.candidateRoot));
    return output + "}";
}

std::string libraryJson(const LibraryReport &report) {
    std::string output = "{\"error\":" +
        (report.error.empty() ? std::string("null") : jsonString(report.error)) +
        ",\"path\":" + jsonString(utf8(report.path)) + ",\"roots\":[";
    for (size_t index = 0; index < report.roots.size(); ++index) {
        if (index) output += ',';
        output += rootJson(report.roots[index]);
    }
    return output + "],\"schema\":\"kiki-library-inspection/v2\"}";
}

std::string sysrootJson(const SysrootReport &report) {
    std::string output = "{\"guest_abi\":" + jsonString(report.guestAbi) +
        ",\"interpreter\":" +
        (report.interpreter.empty() ? std::string("null") : jsonString(report.interpreter)) +
        ",\"issues\":" + issuesJson(report.issues) +
        ",\"path\":" + jsonString(utf8(report.path)) +
        ",\"platform\":" + jsonString(report.platform) +
        ",\"schema\":\"kiki-sysroot-inspection/v1\",\"structurally_compatible\":" +
        (report.structurallyCompatible ? "true" : "false");
    if (!report.detectedPlatform.empty())
        output += ",\"detected_platform\":" + jsonString(report.detectedPlatform);
    return output + "}";
}

std::wstring rootText(const RootReport &report) {
    std::wstring output = L"path=" + report.path + L"\r\nlayout_status=" +
        wide(report.layoutStatus) + L"\r\nkind=" + wide(report.kind) + L"\r\n";
    const std::vector<std::pair<const wchar_t *, std::string>> fields{
        {L"game_id", report.identity.gameId}, {L"version", report.identity.version},
        {L"title_dir", report.identity.titleDirectory}, {L"sidx", report.identity.sidx},
        {L"platform", report.runtime.platform}, {L"guest_abi", report.runtime.guestAbi},
        {L"game_binary", report.runtime.gameBinary},
        {L"game_sha256", report.runtime.gameSha256},
        {L"interpreter", report.runtime.interpreter}, {L"loader", report.runtime.loader}};
    for (const auto &[name, value] : fields)
        if (!value.empty()) output += name + std::wstring(L"=") + wide(value) + L"\r\n";
    for (const Issue &value : report.issues) output += issueText(value);
    return output;
}

std::wstring libraryText(const LibraryReport &report) {
    std::wstring output;
    if (!report.error.empty()) output += L"error=" + wide(report.error) + L"\r\n";
    output += L"path=" + report.path + L"\r\nroots=" +
              std::to_wstring(report.roots.size()) + L"\r\n";
    for (const RootReport &root : report.roots) {
        std::string id = root.identity.gameId;
        if (!root.identity.version.empty()) id += "@" + root.identity.version;
        output += wide(root.layoutStatus) + L"\t" + wide(id) + L"\t" +
                  root.path + L"\r\n";
    }
    return output;
}

std::wstring sysrootText(const SysrootReport &report) {
    std::wstring output = L"path=" + report.path + L"\r\nplatform=" +
        wide(report.platform) + L"\r\nguest_abi=" + wide(report.guestAbi) +
        L"\r\nstructurally_compatible=" +
        (report.structurallyCompatible ? L"yes\r\n" : L"no\r\n");
    for (const Issue &value : report.issues) output += issueText(value);
    return output;
}

}  // namespace kiki::native::inspect

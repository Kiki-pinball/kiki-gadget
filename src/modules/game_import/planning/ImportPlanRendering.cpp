#include "ImportPlan.h"

#include "ImportPlanDetail.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::importplan {
namespace {

std::string escape(std::string_view value) {
    std::string result = "\"";
    const char hex[] = "0123456789abcdef";
    for (unsigned char character : value) {
        switch (character) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\b': result += "\\b"; break;
            case '\f': result += "\\f"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (character < 0x20) {
                    result += "\\u00";
                    result.push_back(hex[character >> 4]);
                    result.push_back(hex[character & 15]);
                } else {
                    result.push_back(static_cast<char>(character));
                }
        }
    }
    result.push_back('"');
    return result;
}

std::string nullable(const std::string &value) {
    return value.empty() ? "null" : escape(value);
}

std::string nullable(const std::wstring &value) {
    return value.empty() ? "null" : escape(utf8(value));
}

std::string identityJson(const zip::ImageMember &value) {
    return "{\"crc32\":" + escape(detail::crc32(value.crc32)) +
           ",\"member\":" + escape(value.name) +
           ",\"schema\":1,\"size\":" + std::to_string(value.size) + "}";
}

}  // namespace

std::string toJson(const Report &report) {
    std::string result = "{\"archive\":{\"eligible_members\":[";
    for (size_t index = 0; index < report.eligibleMembers.size(); ++index) {
        if (index) result += ',';
        result += escape(report.eligibleMembers[index].name);
    }
    result += "],\"requested_member\":" + nullable(report.requestedMember) +
              ",\"selected_identity\":" +
              (report.hasSelectedIdentity ? identityJson(report.selectedIdentity)
                                          : "null") +
              ",\"selected_member\":" + nullable(report.selectedMember) + "},";
    result += "\"cache\":{\"collision_paths\":[";
    for (size_t index = 0; index < report.cacheCollisions.size(); ++index) {
        if (index) result += ',';
        result += escape(utf8(report.cacheCollisions[index]));
    }
    result += "],\"creation_access\":" + escape(report.cacheCreationAccess) +
              ",\"manifest_path\":" + nullable(report.cacheManifestPath) +
              ",\"mode\":" + escape(report.cacheMode) +
              ",\"partial_path\":" + nullable(report.cachePartialPath) +
              ",\"path\":" + nullable(report.cachePath) +
              ",\"resolved_path\":" + nullable(report.resolvedCache) + "},";
    result += "\"destination\":{\"creation_access\":\"unverified\",\"exists\":" +
              std::string(report.destinationExists ? "true" : "false") +
              ",\"path\":" + escape(utf8(report.destinationPath)) +
              ",\"resolved_path\":" + escape(utf8(report.resolvedDestination)) + "},";
    result += "\"identity\":{\"game_id\":" + nullable(report.gameId) +
              ",\"game_version\":" + nullable(report.gameVersion) +
              ",\"known\":" +
              std::string(report.identityKnown ? "true" : "false") + "},";
    result += "\"issues\":[";
    for (size_t index = 0; index < report.issues.size(); ++index) {
        if (index) result += ',';
        const Issue &issue = report.issues[index];
        result += "{\"code\":" + escape(issue.code) +
                  ",\"message\":" + escape(issue.message);
        if (!issue.path.empty())
            result += ",\"path\":" + escape(utf8(issue.path));
        result += ",\"severity\":\"error\"}";
    }
    result += "],\"key\":{\"file_present\":" +
              std::string(report.keyFilePresent ? "true" : "false") +
              ",\"path\":" + nullable(report.keyPath) +
              ",\"provided\":" +
              std::string(report.keyProvided ? "true" : "false") +
              ",\"required\":" +
              (report.keyRequired < 0 ? "null" :
               report.keyRequired ? "true" : "false") +
              ",\"resolved_path\":" + nullable(report.resolvedKey) +
              ",\"status\":" + escape(report.keyStatus) + "},";
    result += "\"operation\":\"extractall-kiki\",\"prerequisites\":[";
    for (size_t index = 0; index < report.prerequisites.size(); ++index) {
        if (index) result += ',';
        const Finding &item = report.prerequisites[index];
        result += "{\"code\":" + escape(item.code) +
                  ",\"message\":" + escape(item.message);
        if (!item.path.empty())
            result += ",\"path\":" + escape(utf8(item.path));
        result += ",\"status\":" + escape(item.status) + "}";
    }
    result += "],\"ready\":" + std::string(report.ready ? "true" : "false") +
              ",\"schema\":\"kiki-import-plan/v1\",\"source\":{\"kind\":" +
              nullable(report.sourceKind) + ",\"path\":" +
              escape(utf8(report.sourcePath)) + ",\"platform\":" +
              nullable(report.platform) + ",\"resolved_path\":" +
              escape(utf8(report.resolvedSource)) + "},\"status\":" +
              escape(report.status) + "}";
    return result;
}

std::wstring toText(const Report &report) {
    std::wstring result = L"status=" + wide(report.status) + L"\r\nready=" +
        (report.ready ? L"yes" : L"no") + L"\r\nsource=" +
        report.resolvedSource + L"\r\ndestination=" + report.destinationPath +
        L"\r\nmember=" + wide(report.selectedMember) + L"\r\ncache=" +
        wide(report.cacheMode) + L"\r\nplatform=" +
        wide(report.platform.empty() ? "deferred" : report.platform) +
        L"\r\nidentity=" +
        wide(report.identityKnown ? report.gameId + " " + report.gameVersion
                                  : "unknown") +
        L"\r\nkey=" + wide(report.keyStatus) + L"\r\n";
    for (const Issue &issue : report.issues) {
        result += wide(issue.code) + L": " + wide(issue.message);
        if (!issue.path.empty()) result += L" (" + issue.path + L")";
        result += L"\r\n";
    }
    return result;
}

}  // namespace kiki::native::importplan

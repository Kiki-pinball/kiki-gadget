#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace kiki::native::forum {
enum class Provider { None, VPUniverse, VPForums };
Provider providerForUrl(std::wstring_view url);
const wchar_t *providerName(Provider provider);
std::wstring resolveUrl(std::wstring_view base, std::wstring_view reference);
struct DownloadChoice {
    std::wstring name, detail, url;
};
struct DownloadFlow {
    std::vector<std::wstring> visited;
    bool visit(const std::wstring &url, std::wstring *error);
};
struct DownloadPage {
    enum class Kind { Unrecognized, Continue, ChooseFile, Confirm, External };
    Kind kind = Kind::Unrecognized;
    std::wstring nextUrl, message;
    std::vector<DownloadChoice> choices;
};
DownloadPage parseDownloadPage(Provider provider, std::wstring_view url, std::string_view html);
std::string hiddenFormValue(std::string_view html, std::string_view name);
bool vpForumsSignedInPage(std::string_view html);
// Public member search results only. Ignore profile links in navigation,
// comments and other unrelated page content.
struct MemberProfile { std::wstring name, url; };
std::vector<MemberProfile> vpUniverseMembers(std::string_view html);
/* One log-safe line describing a page's download-shaped links and forms
 * for the session log: each same-site anchor and form action carrying a
 * "do" parameter, as its action and parameter names only, counted;
 * whether a disclaimer and its agree link exist; and how often
 * "do_download" occurs outside anchors (a script or button). Never a
 * value, so member keys and hashes stay out of the log. */
std::wstring describeDownloadPage(Provider provider, std::wstring_view url,
                                  std::string_view html);
/* The total size a VPUniverse file page advertises ("7.08 MB"), read from
 * its schema.org metadata; empty when the page does not say
 * (ForumDownloadSummary.cpp). */
std::wstring downloadPageFileSize(std::string_view html);
/* One line saying what a fetched download page holds: the ChooseFile
 * listing names the exact files, otherwise the advertised total size
 * stands in; empty when neither is known. */
std::wstring downloadContentsLine(const DownloadPage &page,
                                  const std::wstring &totalSize);
}

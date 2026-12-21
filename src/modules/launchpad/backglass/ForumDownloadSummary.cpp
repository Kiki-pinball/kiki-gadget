#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ForumDownloadPage.h"

#include "platform/windows/PortableEnvironment.h"

/* What one fetch of a download page can say about the download, for the
 * Backglass tool's selected-row detail line. A VPUniverse file page names
 * its total size in a schema.org block ("fileSize": "7.08 MB", verified
 * live 2026-09-15); the per-file listing only appears once the signed-in
 * download flow reaches its ChooseFile step, so the summary reports
 * whichever of the two the fetched page actually carried. */
namespace kiki::native::forum {
namespace {

constexpr std::string_view kFileSizeKey = "\"fileSize\"";

/* "7.08 MB" is believable; markup or a novel is not. The value lands in a
 * UI status line, so anything but a short size-like token is refused. */
bool plausibleSizeText(std::string_view value) {
    if (value.empty() || value.size() > 24) return false;
    for (char character : value) {
        const bool ok = (character >= '0' && character <= '9') ||
                        (character >= 'A' && character <= 'Z') ||
                        (character >= 'a' && character <= 'z') ||
                        character == '.' || character == ',' ||
                        character == ' ';
        if (!ok) return false;
    }
    return true;
}

}  // namespace

std::wstring downloadPageFileSize(std::string_view html) {
    std::size_t cursor = 0;
    while ((cursor = html.find(kFileSizeKey, cursor)) !=
           std::string_view::npos) {
        std::size_t at = cursor + kFileSizeKey.size();
        cursor = at;
        while (at < html.size() && (html[at] == ' ' || html[at] == '\t'))
            ++at;
        if (at >= html.size() || html[at] != ':') continue;
        ++at;
        while (at < html.size() && (html[at] == ' ' || html[at] == '\t'))
            ++at;
        if (at >= html.size() || html[at] != '"') continue;
        const std::size_t end = html.find('"', at + 1);
        if (end == std::string_view::npos) return {};
        const std::string_view value = html.substr(at + 1, end - at - 1);
        if (plausibleSizeText(value)) return wide(std::string(value));
        cursor = end;
    }
    return {};
}

std::wstring downloadContentsLine(const DownloadPage &page,
                                  const std::wstring &totalSize) {
    if (page.kind == DownloadPage::Kind::ChooseFile &&
        !page.choices.empty()) {
        if (page.choices.size() == 1) {
            const DownloadChoice &only = page.choices.front();
            return L"Contains: " + only.name +
                   (only.detail.empty() ? L"" : L" (" + only.detail + L")");
        }
        return L"Contains " + std::to_wstring(page.choices.size()) +
               L" files - the download will ask which.";
    }
    if (!totalSize.empty()) return L"Page total: " + totalSize + L". Individual file sizes appear in the download picker.";
    return {};
}

}  // namespace kiki::native::forum

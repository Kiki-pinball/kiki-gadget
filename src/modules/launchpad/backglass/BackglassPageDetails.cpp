#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassWindowDetail.h"

#include "modules/updates/download/Download.h"

/* The selected spreadsheet row's download details: one background fetch of
 * the row's VPUniverse page, summarised to a single line on the message
 * row ("Page total: 7.08 MB", or the file listing when the page carries
 * one). The fetch is a nicety, so it stays silent on every failure, runs
 * only for the one host whose downloads the tool can drive, and only while
 * that host's session is signed in -- the same gate as the Download
 * button. Results are cached per URL for the window's lifetime. */
namespace kiki::native::backglass {
namespace {

/* A download page is text; this only stops a runaway response. */
constexpr std::uint64_t kMaximumDetailPageBytes = 4ULL * 1024 * 1024;

}  // namespace

void State::requestSelectedPageDetails() {
    const BackglassOption *selected = selectedOption();
    if (!selected || !onVpUniverse(selected->pageUrl)) return;
    if (session.provider() != forum::Provider::VPUniverse ||
        !session.signedIn())
        return;
    const std::wstring url = selected->pageUrl;
    if (pageDetails.count(url) || !pageDetailsRequested.insert(url).second)
        return;
    HWND target = window;
    workers.run([target, url](const CancelToken &cancel) {
        auto result = std::make_unique<PageDetails>();
        result->pageUrl = url;
        std::string html;
        std::wstring ignored;
        if (!cancel->load() &&
            downloadHttpsBytes(url, kMaximumDetailPageBytes, &html, &ignored)) {
            const forum::DownloadPage page = forum::parseDownloadPage(
                forum::Provider::VPUniverse, url, html);
            result->detail = forum::downloadContentsLine(
                page, forum::downloadPageFileSize(html));
        }
        if (!cancel->load())
            postResult(target, kPageDetailsReady, 0, std::move(result));
    });
}

void State::pageDetailsReady(std::unique_ptr<PageDetails> result) {
    workers.reap();
    if (!result) return;
    // A completed file chooser may already have supplied the actual contents.
    // A slower landing-page fetch must not replace those with a pack total.
    if (!pageDetails.try_emplace(result->pageUrl, result->detail).second) return;
    const BackglassOption *selected = selectedOption();
    if (selected && selected->pageUrl == result->pageUrl)
        refreshSelectionMessage();
}

}  // namespace kiki::native::backglass

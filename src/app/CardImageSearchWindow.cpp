#define NOMINMAX
#include "KikiGadgetOperations.h"
#include "DiscoveryDialog.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "platform/windows/BrowserView.h"
#include "platform/windows/WicImage.h"
#include "modules/updates/download/Download.h"
#include <wincrypt.h>
#include <fstream>

namespace kiki::gadget_app {
namespace {
namespace dialog = native::dialog_chrome;
enum { Query = 9200, Done, Hint, Quality };

std::wstring searchUrl(const std::wstring &query) {
    std::wstring encoded;
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    for (unsigned char c : native::utf8(query)) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') encoded += c;
        else { encoded += L'%'; encoded += hex[c >> 4]; encoded += hex[c & 15]; }
    }
    return L"https://www.google.com/search?udm=2&q=" + encoded;
}
bool saveDataImage(const std::wstring &url, const std::wstring &path, std::wstring *error) {
    size_t start = std::wstring::npos;
    for (const auto prefix : {L"data:image/png;base64,", L"data:image/jpeg;base64,", L"data:image/webp;base64,"})
        if (url.rfind(prefix, 0) == 0) start = wcslen(prefix);
    DWORD bytes = 0;
    if (start == url.npos || url.size() > 48 * 1024 * 1024 ||
        !CryptStringToBinaryW(url.c_str() + start, static_cast<DWORD>(url.size() - start), CRYPT_STRING_BASE64, nullptr, &bytes, nullptr, nullptr)) {
        *error = L"This image cannot be imported. Select its full-size preview or a different result."; return false;
    }
    std::vector<BYTE> decoded(bytes);
    if (!CryptStringToBinaryW(url.c_str() + start, static_cast<DWORD>(url.size() - start), CRYPT_STRING_BASE64, decoded.data(), &bytes, nullptr, nullptr)) return false;
    std::ofstream output(fs::path(path), std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char *>(decoded.data()), bytes); output.close();
    if (!output) { *error = L"Could not save the selected image."; return false; }
    return true;
}
struct ImageDialog final : discovery::Dialog {
    AppState *app;
    native::browser_view::View browser;
    kiki::launchpad::dashboard::ArtworkCache preview;
    std::wstring initial, selected, accepted, error;
    fs::path temporary;
    bool ok = false;
    bool previewOnly = false;
    UINT imageWidth = 0, imageHeight = 0;
    explicit ImageDialog(AppState *state) : app(state), initial(selectedDashboardDisplayName(state)) {
        title = L"Find card image";
        dialogStyle = true;
    }
    ~ImageDialog() override {
        cancelled = true; if (worker.joinable()) worker.join(); browser.close();
        if (!temporary.empty() && accepted.empty()) DeleteFileW((temporary / L"selection.img").c_str());
        // Accepted file is removed by the caller after copying it to artwork storage.
        std::error_code ec; if (accepted.empty() && !temporary.empty()) fs::remove(temporary, ec);
    }
    void create() override {
        searchEdit(Query, initial); add(L"BUTTON", L"Search", WS_TABSTOP, Search);
        add(L"BUTTON", L"Done", WS_TABSTOP, Done); EnableWindow(control(Done), FALSE);
        add(L"STATIC", L"Select a result to check the image size. Click Done to use it on the game card.",
            SS_LEFT | SS_NOPREFIX, Hint);
        add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, Quality);
        status(L"Search runs only when you click Search or press Enter.");
        dialog::watchButtons(window);
    }
    void paintHeader(HDC dc, const RECT &client) override {
        dialog::paintHeader(window, dc, client, brushes.theme(), title, initial);
    }
    bool drawItem(const DRAWITEMSTRUCT &item) override {
        if (item.CtlType != ODT_BUTTON) return false;
        dialog::drawButton(&item, brushes.theme(), {0, Close, 0, selected.empty() ? Search : Done});
        return true;
    }
    RECT cardBounds() const { return {px(810), px(204), px(1048), px(442)}; }
    RECT resultsBounds() const { return {px(24), px(164), px(786), px(604)}; }
    void layout() override {
        dialog::layoutCaption(window, {Close});
        place(Query, 24, 96, 862, 40);
        place(Search, 898, 96, 150, 40);
        place(Quality, 810, 458, 238, 56);
        place(Hint, 810, 526, 238, 78);
        place(Status, 24, 646, 844, 54);
        dialog::layoutActions(window, {{Done, 152}});
        RECT content = resultsBounds();
        InflateRect(&content, -px(8), -px(8));
        browser.resize(content);
        updateQuality();
    }
    void updateQuality() {
        InvalidateRect(control(Search), nullptr, FALSE);
        if (selected.empty()) { SetWindowTextW(control(Quality), L""); return; }
        // The owner control is already measured in physical pixels, including
        // Windows display scaling. Cover cropping must satisfy both dimensions.
        RECT card{};
        GetClientRect(GetDlgItem(app->window, IdSimpleAddGameCard), &card);
        const auto width = std::max(1L, card.right - card.left);
        const auto height = std::max(1L, card.bottom - card.top);
        const bool enlarge = imageWidth < static_cast<UINT>(width) || imageHeight < static_cast<UINT>(height);
        const auto dimensions = std::to_wstring(imageWidth) + L" x " + std::to_wstring(imageHeight) + L" px";
        const auto quality = dimensions + (previewOnly ? L" (preview)\r\n" : L"\r\n") +
            (enlarge ? L"Low resolution for the large card." : L"Enough pixels at the current card size.");
        SetWindowTextW(control(Quality), quality.c_str());
        const auto target = std::to_wstring(width) + L" x " + std::to_wstring(height);
        std::wstring detail = enlarge
            ? L"This image needs enlarging to fill the " + target + L" px large card after cropping and may look pixelated. Choose a larger image for sharper artwork."
            : L"The source covers the " + target + L" px large card without enlargement. Larger windows may need more pixels.";
        if (previewOnly) detail = L"Only a preview was available. " + detail;
        status(detail);
    }
    bool loadImage(const std::wstring &url, const std::wstring &path) {
        error.clear();
        bool saved = false;
        if (url.rfind(L"data:image/", 0) == 0) saved = saveDataImage(url, path, &error);
        else {
            std::uint64_t bytes = 0;
            saved = native::downloadFile(url, path, 32ULL * 1024 * 1024, &bytes, &error,
                [this](std::uint64_t) { return !cancelled; });
        }
        native::wic_image::Image decoded;
        if (!saved || cancelled || !native::wic_image::decode(path, &decoded)) return false;
        imageWidth = decoded.width;
        imageHeight = decoded.height;
        return true;
    }
    void pick(const native::browser_view::View::ImageSelection &image) {
        if (busy || closing) return;
        accepted.clear(); EnableWindow(control(Done), FALSE);
        if (!selected.empty()) { preview.forget(selected); DeleteFileW(selected.c_str()); }
        selected.clear(); InvalidateRect(window, nullptr, FALSE);
        imageWidth = imageHeight = 0;
        updateQuality();
        if (image.pending) { status(L"Looking for the full-resolution image..."); return; }
        if (temporary.empty()) {
            std::error_code ec;
            temporary = fs::path(app->paths.dataRoot) / L"cache" /
                (L"card-search-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
            fs::create_directories(temporary.parent_path(), ec);
            if (ec || !fs::create_directory(temporary, ec)) { temporary.clear(); status(L"Could not create image preview storage."); return; }
        }
        const auto path = (temporary / L"selection.img").wstring();
        status(L"Loading the best available image...");
        start([this, image, path] {
            previewOnly = image.previewOnly;
            ok = loadImage(image.source, path);
            if (!ok && !cancelled && !image.fallback.empty()) {
                DeleteFileW(path.c_str());
                ok = loadImage(image.fallback, path);
                previewOnly = true;
            }
        }, [this, path] {
            if (!ok) {
                DeleteFileW(path.c_str());
                EnableWindow(control(Done), FALSE);
                status(error.empty() ? L"That result could not be decoded. Try its larger image or choose another result." : error);
                return;
            }
            selected = path;
            EnableWindow(control(Done), TRUE);
            updateQuality();
            InvalidateRect(window, nullptr, FALSE);
        });
    }
    void command(int id, int) override {
        if (id == Search) {
            const auto query = text(Query);
            if (query.find_first_not_of(L" \t\r\n") == query.npos) { status(L"Enter a game name or image search terms."); return; }
            EnableWindow(control(Done), FALSE);
            if (!selected.empty()) { preview.forget(selected); DeleteFileW(selected.c_str()); selected.clear(); }
            updateQuality();
            InvalidateRect(window, nullptr, FALSE);
            browser.openImageSearch(window, app->paths.dataRoot, searchUrl(query),
                [this](const std::wstring &message) { if (!busy && selected.empty()) status(message.empty() ? L"Click an image to preview it for your card." : message); },
                [this](const native::browser_view::View::ImageSelection &image) { pick(image); });
            layout();
        } else if (id == Done && !selected.empty()) { accepted = selected; DestroyWindow(window); }
    }
    void paint(HDC dc, const RECT &client) override {
        const auto &theme = brushes.theme();
        const auto c = dialog::colors(theme);
        const auto dpi = native::dpi_scaling::forWindow(window);
        const RECT results = resultsBounds();
        // The web view covers the placeholder only after an explicit search.
        native::ui_style::toolPanel(window, dc, results, theme, c.well, c.line);
        native::ui_style::drawLabel(dc, {results.left + px(12), px(344), results.right - px(12), px(380)},
            dpi, L"Search for a card image", c.well, c.text, dialog::style::item, true,
            DWRITE_TEXT_ALIGNMENT_CENTER);
        native::ui_style::drawLabel(dc, {results.left + px(12), px(382), results.right - px(12), px(414)},
            dpi, L"Enter a game name or keywords above and press Enter.", c.well, c.muted,
            dialog::style::secondary, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        const auto card = cardBounds();
        native::ui_style::drawLabel(dc, {card.left, results.top, card.right, card.top - px(8)},
            dpi, L"Card preview", theme.background, c.text, dialog::style::item, true);
        native::ui_style::toolPanel(window, dc, card, theme, c.well, c.line);
        if (!selected.empty()) preview.drawCoverImage(dc, card, selected);
        else native::ui_style::drawLabel(dc, {card.left + px(8), px(300), card.right - px(8), px(346)},
            dpi, busy ? L"Loading image..." : L"No image selected", c.well, c.muted,
            dialog::style::secondary, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        dialog::rule(dc, {results.left, px(624), client.right - px(24), px(625)}, theme);
    }
    void idle() override {
        if (preview.service()) {
            const RECT card = cardBounds();
            InvalidateRect(window, &card, FALSE);
        }
    }
    void destroy() override { browser.close(); }
};
}
void findArtworkForSelectedDashboardItem(AppState *state) {
    if (!state || !selectedSimpleTable(state)) return;
    ImageDialog dialog(state); dialog.show(state->window, state->workbench.launchpadPalette, 1072, 710);
    if (dialog.accepted.empty()) return;
    applyArtworkForSelectedDashboardItem(state, dialog.accepted);
    DeleteFileW(dialog.accepted.c_str());
    std::error_code ec; fs::remove(dialog.temporary, ec);
}
} // namespace kiki::gadget_app

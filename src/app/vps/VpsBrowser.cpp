#include "VpsBrowser.h"
#include "VpsFeedbackDialog.h"
#include "TablePermissions.h"
#include "modules/launchpad/backglass/ForumDownloadPage.h"
#include "platform/windows/dialogs/Notice.h"
#include "platform/windows/dialogs/TextInputStyle.h"

namespace kiki::gadget_app::vps_ui {
namespace {
constexpr wchar_t searchHint[] = L"Search by table, creator, manufacturer or year";

// The Windows cue uses system gray even on a dark palette. Keep the native
// cue for accessibility, and paint only the empty line in the dialog color.
LRESULT CALLBACK searchField(HWND edit, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    if ((message != WM_PAINT && message != WM_PRINTCLIENT) || !IsWindowEnabled(edit) ||
        GetWindowTextLengthW(edit) != 0)
        return DefSubclassProc(edit, message, wp, lp);
    HIGHCONTRASTW hc{sizeof(hc), 0, nullptr};
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) || (hc.dwFlags & HCF_HIGHCONTRASTON))
        return DefSubclassProc(edit, message, wp, lp);
    const auto &view = *reinterpret_cast<const VpsBrowser *>(data);
    PAINTSTRUCT ps{};
    const bool painting = message == WM_PAINT && !wp;
    HDC dc = painting ? BeginPaint(edit, &ps) : reinterpret_cast<HDC>(wp);
    if (dc) {
        const int saved = SaveDC(dc);
        RECT client{}, line{};
        GetClientRect(edit, &client);
        SendMessageW(edit, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&line));
        FillRect(dc, &client, view.brushes.panel());
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(edit, WM_GETFONT, 0, 0)));
        SetTextColor(dc, view.colors.muted);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, searchHint, -1, &line, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        RestoreDC(dc, saved);
    }
    if (painting) EndPaint(edit, &ps);
    return 0;
}
}

VpsBrowser::VpsBrowser(const std::filesystem::path &folder, const std::wstring &scheme,
                       vps::ThumbnailPainter::CachePath resolve)
    : Panel(folder, scheme, 940, 734), preview(std::move(resolve)) { title = L"Download from VPS"; }

VpsBrowser::~VpsBrowser() {
    cancelled = true;
    if (worker.joinable()) worker.join();
    destroy();
}
void VpsBrowser::destroy() {
    stopImages = true;
    if (previewWorker.joinable()) previewWorker.join();
}

void VpsBrowser::setup() {
    searchEdit(Query, initialQuery);
    SendMessageW(control(Query), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(searchHint));
    SetWindowSubclass(control(Query), searchField, 2, reinterpret_cast<DWORD_PTR>(this));
    addList(Games, L"Tables");
    initial = Query;
    feedback::read(config, library);
    if (loaded) { buildIndex(); search(); }
    else loadCatalog();
}

void VpsBrowser::loadCatalog() {
    error.clear();
    status(L"Loading the Virtual Pinball Spreadsheet…");
    start([this] {
        ok = vps::loadDatabase(&database, &report, &error, [this](std::uint64_t) { return !cancelled; });
        if (ok) buildIndex();
    }, [this] {
        loaded = ok;
        if (loaded) { search(); focus(Query); }
        else { status(error); focus(Retry); }
    });
    layout();
}

void VpsBrowser::actions() {
    message.clear();
    layout();
}
void VpsBrowser::status(const std::wstring &value) {
    message = value;
    layout();
}
void VpsBrowser::idle() {
    if (!loaded || closing) return;
    if (!busy && searchAt && GetTickCount64() >= searchAt) search();
    servicePreview();
}

void VpsBrowser::command(int id, int notification) {
    if (id == Query && notification == EN_CHANGE) {
        searchAt = GetTickCount64() + 160;
        return;
    }
    if (id == Retry && loaded) { filter.clear(); id = Clear; }
    if (id == Search || id == Retry) {
        if (!loaded) loadCatalog(); else search();
        return;
    }
    if (id == Spreadsheet) { openSite(window, vps::kVpsSpreadsheetUrl); return; }
    if (id == Overview || id == Preferences || id == Draft) {
        if (id == Draft && current) {
            FeedbackDialog view(config, palette, &*current);
            view.screen = FeedbackDialog::Screen::Drafting;
            view.open(window);
        } else showFeedback(window, config, palette, id == Preferences && current ? &*current : nullptr);
        feedback::read(config, library);
        layout();
        return;
    }
    if (id == Details) {
        native::notice::show(window, message.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
        if (loaded) actions();
        return;
    }
    if (!loaded) return;
    if (id == Games && notification == LBN_SELCHANGE) selectGame();
    else if (id == Releases || (id == Games && notification == LBN_DBLCLK)) pickRelease();
    else if (id == Site) pickSite();
    else if (id == Sort) { alphabetical = !alphabetical; search(true); }
    else if (id == Clear) {
        SetWindowTextW(control(Query), L""); search(); focus(Query);
    } else if (current) {
        const auto &r = *current;
        switch (id) {
        case Picture: showPreview(); break;
        case Permissions: showTablePermissions(window, config, palette, r); break;
        case People: credits(window, palette, r); break;
        case Rate: openSite(window, r.page.link(Action::Rate)); break;
        case Comment: openSite(window, r.page.link(Action::Comment)); break;
        case Reports: openSite(window, r.page.url); break;
        case OpenPage: openSite(window, release()->pageUrl); break;
        case Reminder: {
            const auto key = std::make_pair(r.fileId, r.page.url);
            if (SendMessageW(control(Reminder), BM_GETCHECK, 0, 0) == BST_CHECKED) optedOut.erase(key);
            else optedOut.insert(key);
            redraw();
            break;
        }
        }
    }
}

void VpsBrowser::arrange() {
    button(Spreadsheet, L"Virtual Pinball Spreadsheet", {24, 55, 275, 32}, Look::Plain, Icon::Download, Icon::Open);
    button(Overview, L"Feedback reminders", {728, 55, 164, 32}, Look::Plain, Icon::Bell);
    button(Search, L"Search tables", {24, 100, 38, 43}, Look::Tool, Icon::Search, Icon::None, loaded);
    scaleInput(Query);
    const bool empty = text(Query).empty();
    auto query = pixels({64, 100, empty ? 641 : 599, 43});
    native::text_input_style::place(control(Query), query.left, query.top, query.right-query.left, query.bottom-query.top);
    if (!empty) button(Clear, L"Clear search", {668, 103, 37, 37}, Look::Tool, Icon::Close);
    button(Site, filter.empty() ? L"All sites" : filter, {717, 100, 198, 43}, Look::Picker, Icon::Filter, Icon::Down, loaded);
    button(Sort, alphabetical ? L"Sort by last update" : L"Sort alphabetically", {296, 159, 40, 34},
           Look::Tool, Icon::Sort, Icon::None, loaded);
    button(Accounts, L"Download accounts", {25, 686, 142, 30}, Look::Link);
    if (!current) {
        ShowWindow(control(Games), SW_HIDE);
        if (!busy) button(Retry, loaded ? L"Clear filters" : L"Try again", {530, 422, 188, 42}, Look::Outline);
        if (!message.empty()) button(Details, message, {25, 648, 890, 36}, Look::Plain);
        return;
    }
    const auto &r = *current;
    const auto *item = release();
    const bool manual = native::forum::providerForUrl(item->pageUrl) == native::forum::Provider::None;
    placeList(Games, {26, 195, 318, 439}, 73);
    button(People, r.credit(), {366, 256, 372, 34}, Look::Link);
    button(Releases, joined({item->version.empty() ? L"VPX" : item->version, siteFor(*item)}),
           {366, 332, 372, 42}, Look::Picker, Icon::None, Icon::Down);
    if (!item->thumbnailUrl.empty())
        button(Picture, L"Enlarge preview", {758, 178, 136, 242}, Look::Picture);
    if (!r.page.url.empty()) {
        if (r.page.hasTabs()) {
            button(Rate, L"Rate table", {366, 523, 150, 42}, Look::Normal, Icon::Star, Icon::Open);
            button(Comment, L"Leave a comment", {528, 523, 210, 42}, Look::Normal, Icon::Comment, Icon::Open);
        } else button(Comment, L"Rate or comment on " + r.page.site, {366, 523, 354, 42}, Look::Normal, Icon::Star, Icon::Open);
        button(Draft, L"Draft here", {755, 528, 139, 32}, Look::Link, Icon::Pencil);
        button(Reports, L"Read existing reports on " + r.page.site, {460, 574, 434, 28}, Look::Link, Icon::None, Icon::Open);
    }
    button(LocalFile, L"Install from file…", {173, 686, 145, 30}, Look::Link);
    button(Permissions, L"Permissions", {324, 686, 120, 30}, Look::Link);
    button(OpenPage, L"Table page", {599, 663, 135, 44}, Look::Outline, Icon::None, Icon::Open);
    button(Install, manual ? L"Install VPX…" : L"Download VPX", {746, 663, 169, 44}, Look::Primary, Icon::Download);
    if (!message.empty()) button(Details, message, {25, 650, 556, 34}, Look::Plain, Icon::None, Icon::Open);
    else if (const auto *e = receipt())
        button(Preferences, e->status() + L"  ·  Manage feedback", {25, 650, 552, 34}, Look::Link,
               e->mode == Mode::Done ? Icon::Check : Icon::Bell);
    else if (!r.page.url.empty()) {
        button(Reminder, L"Remind me to give feedback after 3 plays", {24, 650, 546, 34}, Look::Check);
        SendMessageW(control(Reminder), BM_SETCHECK, remind() ? BST_CHECKED : BST_UNCHECKED, 0);
    }
}
} // namespace kiki::gadget_app::vps_ui

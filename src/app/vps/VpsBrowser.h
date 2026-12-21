#pragma once
#include "VpsPanel.h"
#include "modules/launchpad/backglass/BackglassThumbnails.h"
#include <optional>
#include <set>

namespace kiki::gadget_app::vps_ui {
namespace vps = native::backglass;
struct VpsBrowser : Panel {
    enum { Query = 9100, Games, Releases, Install, Accounts, OpenPage, LocalFile,
           Site, Sort, Clear, People, Rate, Comment, Reports, Spreadsheet, Overview,
           Reminder, Preferences, Draft, Permissions, Picture, Details, Retry };
    struct SearchRow {
        size_t game = 0;
        std::wstring fields;
        std::vector<std::wstring> sites, releaseFields;
    };
    struct Match { size_t game; std::vector<size_t> releases; std::uint64_t updated; };
    vps::Database database;
    vps::LoadReport report;
    std::vector<SearchRow> index;
    std::vector<Match> matches;
    std::vector<std::wstring> sites;
    std::wstring initialQuery, filter, message, error;
    std::optional<Release> current;
    feedback::Library library;
    std::set<std::pair<std::wstring, std::wstring>> optedOut;
    int selected = -1, version = 0;
    bool loaded = false, ok = false, alphabetical = false;
    std::uint64_t searchAt = 0;
    vps::ThumbnailPainter preview;
    std::set<std::wstring> visible, failed, cached;
    std::thread previewWorker;
    std::atomic<bool> stopImages{false}, previewFinished{false};
    std::wstring fetching;
    bool downloadedPreview = false;
    VpsBrowser(const std::filesystem::path &folder, const std::wstring &palette,
               vps::ThumbnailPainter::CachePath resolve = vps::thumbnailCachePath);
    ~VpsBrowser() override;
    void setup() override;
    void arrange() override;
    void command(int id, int notification) override;
    void idle() override;
    void destroy() override;
    void status(const std::wstring &value) override;
    void draw(Surface2D &) override;
    void photos(HDC) override;
    void row(Surface2D &, const DRAWITEMSTRUCT &, float, float, float) override;
    void rowPhoto(const DRAWITEMSTRUCT &) override;
    const vps::VpsGame *game() const;
    const vps::BackglassOption *release() const;
    const feedback::Entry *receipt() const;
    bool remind() const;
    void loadCatalog();
    void buildIndex();
    void search(bool keep = false);
    void selectGame();
    void selectRelease();
    void pickSite();
    void pickRelease();
    void showPreview();
    void servicePreview();
    void actions();
    static std::wstring siteFor(const vps::BackglassOption &row);
    static std::wstring subtitle(const vps::VpsGame &game);
    std::wstring artwork(const Match &match) const;
};
} // namespace kiki::gadget_app::vps_ui

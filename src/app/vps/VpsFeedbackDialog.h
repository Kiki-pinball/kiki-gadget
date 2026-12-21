#pragma once

#include "VpsPanel.h"
#include "modules/launchpad/backglass/BackglassThumbnails.h"
#include <optional>

namespace kiki::gadget_app::vps_ui {

struct FeedbackDialog final : Panel {
    enum { List = 9400, ViewItem, SnoozeAll, People, Rate, Comment, Reports, Draft, Edit,
           Copy, Back, Later, Done, Disable, Overview, Permissions, Dismiss, Original };
    enum class Screen { Summary, Detail, Drafting, Installed };
    Screen screen = Screen::Summary;
    feedback::Library library;
    std::vector<Release> group;
    std::optional<Release> selected;
    std::vector<std::pair<Release, std::wstring>> drafts;
    native::backglass::ThumbnailPainter images;
    std::wstring note;
    bool readable = true;
    FeedbackDialog(const std::filesystem::path &config, const std::wstring &palette,
                   const Release *release = nullptr, bool installed = false);
    void setup() override;
    void arrange() override;
    void draw(Surface2D &) override;
    void command(int id, int notification) override;
    void row(Surface2D &, const DRAWITEMSTRUCT &, float, float, float) override;
    void photos(HDC dc) override;
    void reload();
    void switchTo(Screen next);
    void update(Mode mode, bool all = false);
    void copyAndOpen();
    std::wstring &draft();
    const feedback::Entry *entry() const { return selected ? library.find(*selected) : nullptr; }
    bool inGroup(const Release &release) const;
};

void showFeedback(HWND owner, const std::filesystem::path &config, const std::wstring &palette,
                  const Release *release = nullptr);
inline auto feedbackHandler(std::filesystem::path config, std::wstring palette) {
    return [config = std::move(config), palette = std::move(palette)](HWND owner, const Release *release) {
        showFeedback(owner, config, palette, release);
    };
}
} // namespace kiki::gadget_app::vps_ui

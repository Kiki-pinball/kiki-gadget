#pragma once

#include "../SetupDialog.h"
#include <cwctype>
#include <functional>
#include <vector>

namespace kiki::gadget_app::guided_setup {

namespace ui = native::ui_style;
using ui::setup::Mark;
enum class Offer { Use, UseAndInstall, Choose, Install, Update, Later, Cancel };

struct VpxChoice : setup_dialog::Page {
    enum { Candidate = 8500, First };
    struct Option {
        Offer result;
        Mark mark;
        const wchar_t *title, *detail;
    };
    std::vector<Option> options;
    Offer result = Offer::Cancel;

    bool create(HWND owner, std::wstring_view palette, const std::wstring &candidate, bool legacy,
                const wchar_t *installDetail) {
        brushes.update(palette);
        const bool found = !candidate.empty();
        icon = Mark::Monitor;
        primary = First;
        subtitle = !found ? L"Kiki uses Visual Pinball 10.9 for Windows."
            : legacy ? L"Your saved installation uses 10.8.1. Kiki requires 10.9."
                     : L"Kiki found an installation on this computer.";
        if (!open(owner, L"KikiGuidedVpxChoice", found ? L"Choose Visual Pinball" : L"Set up Visual Pinball",
                  found ? 508 : 344, native::tool_chrome::OwnedWindowKind::Utility)) return false;
        const Option install{Offer::Install, Mark::Download, L"Install Visual Pinball 10.9",
            L"Choose a new folder for VPX and the matching Kiki plugin."};
        if (found) {
            add(L"EDIT", candidate.c_str(), WS_TABSTOP | ES_READONLY | ES_MULTILINE | ES_AUTOVSCROLL, Candidate);
            if (installDetail)
                options.push_back({Offer::UseAndInstall, Mark::Support,
                    L"Install Kiki support for this VPX", installDetail});
            else
                options.push_back({Offer::Use, Mark::Monitor,
                    legacy ? L"Upgrade this installation to 10.9" : L"Use this installation",
                    legacy ? L"Review the upgrade before replacing files."
                           : L"Check Kiki support and review any changes before installing."});
        } else options.push_back(install);
        options.push_back({Offer::Choose, Mark::Folder,
            found ? L"Choose another installation" : L"Choose existing VPX",
            L"Select VPinballX_BGFX64.exe, the program that opens .vpx tables."});
        if (found) options.push_back(install);
        return addChoices();
    }

    bool createUpdate(HWND owner, std::wstring_view palette, const std::wstring &detail) {
        brushes.update(palette);
        icon = Mark::Warning;
        primary = First;
        subtitle = L"This plugin package needs a newer version of Gadget.";
        if (!open(owner, L"KikiGuidedVpxChoice", L"Update Gadget first", detail.empty() ? 344 : 460,
                  native::tool_chrome::OwnedWindowKind::Utility)) return false;
        if (!detail.empty())
            add(L"EDIT", detail.c_str(), WS_TABSTOP | ES_READONLY | ES_MULTILINE | ES_AUTOVSCROLL, Candidate);
        options = {{Offer::Update, Mark::Download, L"Update Gadget", L"Continue this plugin update after Gadget restarts."},
                   {Offer::Later, Mark::Monitor, L"Later", L"Keep the current installation."}};
        return addChoices();
    }

    bool addChoices() {
        int id = First;
        for (const auto &option : options) {
            const auto description = std::wstring(option.title) + L". " + option.detail;
            add(L"BUTTON", description.c_str(), WS_TABSTOP, id++);
        }
        add(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
        layout();
        return true;
    }

    void arrange(int w, int h) override {
        constexpr int x = ui::setup::inset;
        const int bottom = h-ui::setup::footer;
        int y = ui::setup::headerHeight;
        const int count = static_cast<int>(options.size());
        if (GetDlgItem(window, Candidate)) {
            const int lines = std::clamp(bottom-y-16-count*66-12, 40, count == 2 ? 100 : 60);
            place(Candidate, x, y, w-2*x, lines);
            native::tool_chrome::roundChildWindow(GetDlgItem(window, Candidate), ui::surface_style::actionCorner);
            y += lines+16;
        }
        const int row = (bottom-y-24+12)/count;
        for (int i = 0; i < count; ++i)
            place(First+i, x, y+i*row, w-2*x, row-12);
        place(IDCANCEL, w-x-104, bottom, 104, ui::surface_style::actionHeight);
    }

    bool drawItem(const DRAWITEMSTRUCT &item) const override {
        const int index = static_cast<int>(item.CtlID)-First;
        if (index < 0 || index >= static_cast<int>(options.size())) return false;
        const auto &option = options[index];
        const bool selected = index == 0;
        const bool active = (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
        const auto fill = active ? colors.group : selected ? colors.selected : colors.well;
        const auto edge = selected ? colors.accent : active ? colors.muted : colors.line;
        return ui::drawControl(item.hDC, item.rcItem, native::dpi_scaling::forWindow(window),
            colors.bottom, [&](auto &s, float w, float h) {
                s.box(1, 1, w-2, h-2, fill, ui::card::corner, edge);
                ui::setup::mark(s, option.mark, 30, h/2, colors.accent, fill);
                s.text(59, h/2-12, option.title, 16, colors.text, true,
                       DWRITE_TEXT_ALIGNMENT_LEADING, w-100, 13);
                s.text(59, h/2+11, option.detail, 14, colors.muted, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, w-100, 12);
                s.line(w-27, h/2-5, w-22, h/2, colors.accent, 2);
                s.line(w-27, h/2+5, w-22, h/2, colors.accent, 2);
                if (native::owner_draw_button::focusVisible(item))
                    s.box(6, h/2-13, 3, 26, colors.accent, 1.5f);
            });
    }

    void command(int id) override {
        const int i = id == IDOK ? 0 : id-First;
        if (i < 0 || i >= static_cast<int>(options.size())) return;
        result = options[i].result;
        DestroyWindow(window);
    }
};

struct VpxFolder : setup_dialog::Page {
    enum { Info = 8510, Label, Path, Link, Browse };
    std::wstring version, result;
    std::function<void()> downloadLink;
    std::function<std::wstring(HWND, const std::wstring &)> browse;
    std::function<bool(HWND, const std::wstring &)> validate;

    bool create(HWND owner, std::wstring_view palette, const std::wstring &suggestion) {
        brushes.update(palette);
        icon = Mark::Download;
        subtitle = L"Keep the suggested folder, browse or enter a full path.";
        if (!open(owner, L"KikiGuidedVpxFolder", L"Install Visual Pinball", 374,
                  native::tool_chrome::OwnedWindowKind::Utility)) return false;
        add(L"STATIC", (name() + L"  " + platform + L". " + detail + L" " + signIn).c_str(), SS_OWNERDRAW, Info);
        add(L"STATIC", L"&Installation folder", SS_OWNERDRAW, Label);
        const auto edit = add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, Path);
        add(L"BUTTON", L"Browse...", WS_TABSTOP, Browse);
        add(L"BUTTON", L"Download VPX ZIP in browser", WS_TABSTOP, Link);
        add(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
        add(L"BUTTON", L"Install VPX", WS_TABSTOP, IDOK);
        layout();
        // Selecting at the edit's initial 10 px width leaves even a short path scrolled to its end.
        SendMessageW(edit, EM_SETLIMITTEXT, 1024, 0);
        SetWindowTextW(edit, suggestion.c_str());
        SendMessageW(edit, EM_SETSEL, 0, -1);
        return true;
    }

    void arrange(int w, int h) override {
        constexpr int x = ui::setup::inset;
        const int bottom = h-ui::setup::footer;
        place(Info, x, 88, w-2*x, bottom-198);
        place(Label, x, bottom-92, w-2*x, 22);
        place(Path, x, bottom-64, w-2*x-112, 40);
        place(Browse, w-x-102, bottom-64, 102, 40);
        place(Link, x, bottom, std::min(232, w-300), ui::surface_style::actionHeight);
        footer(w, h, 124);
    }

    bool drawItem(const DRAWITEMSTRUCT &item) const override {
        if (item.CtlID == Label) {
            label(item, L"Installation folder", colors.text, true);
            return true;
        }
        if (item.CtlID != Info && item.CtlID != Link) return false;
        const bool link = item.CtlID == Link;
        return ui::drawControl(item.hDC, item.rcItem, native::dpi_scaling::forWindow(window),
            colors.bottom, [&](auto &s, float w, float h) {
                if (link) {
                    const auto ink = item.itemState & (ODS_SELECTED | ODS_HOTLIGHT) ? colors.text : colors.accent;
                    s.line(3, h/2+5, 13, h/2-5, ink);
                    s.line(5, h/2-5, 13, h/2-5, ink);
                    s.line(13, h/2+3, 13, h/2-5, ink);
                    s.text(24, h/2, setup_dialog::field(window, Link), 14, ink, true,
                           DWRITE_TEXT_ALIGNMENT_LEADING, w-24, 12);
                    if (native::owner_draw_button::focusVisible(item)) s.line(24, h/2+12, w-14, h/2+12, ink);
                    return;
                }
                s.box(.5f, .5f, w-1, h-1, colors.well, ui::card::corner, colors.line);
                ui::setup::mark(s, Mark::Monitor, 29, 27, colors.accent, colors.well);
                s.text(56, 27, name(), 16, colors.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, w-236, 13);
                s.text(w-18, 27, platform, 14, colors.accent, false, DWRITE_TEXT_ALIGNMENT_TRAILING, 160);
                s.text(56, 56, detail, 14, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, w-72, 12);
                s.text(56, 79, signIn, 14, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, w-72, 12);
            });
    }

    void command(int id) override {
        if (id == Browse && browse) {
            const auto selected = browse(window, setup_dialog::field(window, Path));
            if (!selected.empty()) {
                SetDlgItemTextW(window, Path, selected.c_str());
                SetFocus(GetDlgItem(window, Path));
                SendDlgItemMessageW(window, Path, EM_SETSEL, 0, -1);
            }
            return;
        }
        if (id == Link) { if (downloadLink) downloadLink(); return; }
        if (id != IDOK) return;
        const auto value = setup_dialog::field(window, Path);
        auto trimmed = std::wstring_view(value);
        while (!trimmed.empty() && std::iswspace(trimmed.front())) trimmed.remove_prefix(1);
        while (!trimmed.empty() && std::iswspace(trimmed.back())) trimmed.remove_suffix(1);
        const std::wstring folder(trimmed);
        if (!validate || !validate(window, folder)) {
            SetFocus(GetDlgItem(window, Path));
            return;
        }
        result = folder;
        DestroyWindow(window);
    }

private:
    std::wstring name() const { return L"Visual Pinball " + version; }
    static constexpr auto platform = L"Windows x64  \u00b7  BGFX";
    static constexpr auto detail = L"Gadget will download VPX from GitHub and install it with Kiki support.";
    static constexpr auto signIn = L"No GitHub sign-in is required.";
};

} // namespace kiki::gadget_app::guided_setup

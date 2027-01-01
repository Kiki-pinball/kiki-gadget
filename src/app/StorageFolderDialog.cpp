#include "StorageFolderDialog.h"
#include <kiki/kiki_save_paths.h>
#include "SetupDialog.h"
#include "modules/game_import/extraction/RomSetInstallation.h"
#include "modules/game_library/onboarding/LibraryOnboarding.h"
#include <filesystem>

namespace kiki::gadget_app::storage_dialog {
namespace {
using setup_dialog::field;
namespace ui = native::ui_style;
namespace style = ui::setup;
constexpr wchar_t windowClass[] = L"KikiStorageFolderDialog";
enum Control { Intro = 8400, Custom, RomLabel, RomPath, RomBrowse, SaveLabel, SavePath,
               SaveBrowse, Move, Back, Error, Example };
constexpr wchar_t exampleFolder[] = L"Tables\\Deadpool";

struct Dialog : setup_dialog::Page {
    Locations draft;
    const std::wstring romExample = (std::filesystem::path(exampleFolder) /
        native::rom_set_install::spike2TableRoms).make_preferred().wstring();
    const std::wstring saveExample = kiki::saves::root().wstring();
    const Browse &browse;
    bool firstSetup, customPage = false, accepted = false;

    Dialog(const Locations &initial, const Browse &picker, bool first)
        : draft(initial), browse(picker), firstSetup(first) {}

    bool custom() const { return IsDlgButtonChecked(window, Custom) == BST_CHECKED; }

    void arrange(int w, int h) override {
        constexpr int x = style::inset;
        const int width = w-2*x, bottom = h-style::footer;
        const int options = bottom - (firstSetup ? 48 : 86);
        const int rowHeight = std::min(76, (options-88)/2);
        place(Intro, x, 88, width, 26);
        place(Example, x, 124, width, options-136);
        place(Custom, x, options, width, 32);
        const auto row = [&](int label, int path, int button, int y) {
            place(label, x, y, width, 22);
            place(path, x, y+26, width-120, 40);
            place(button, w-x-108, y+26, 108, 40);
        };
        row(RomLabel, RomPath, RomBrowse, 90);
        row(SaveLabel, SavePath, SaveBrowse, 90+rowHeight);
        place(Error, x, 90+2*rowHeight, width, 30);
        place(Move, x, bottom-48, width, 32);
        place(Back, x, bottom, 92, ui::surface_style::actionHeight);
        footer(w, h, w < 465 ? 132 : 172);
    }

    bool drawItem(const DRAWITEMSTRUCT &item) const override {
        if (item.CtlType != ODT_STATIC) return false;
        const auto id = item.CtlID;
        if (id == Example) {
            const auto scale = native::dpi_scaling::forWindow(window);
            if (ui::drawControl(item.hDC, item.rcItem, scale, colors.bottom, [&](auto &s, float w, float h) {
                s.box(.5f, .5f, w-1, h-1, colors.well, ui::card::corner, colors.line);
                s.line(52, h/2, w-18, h/2, colors.line, 1);
                const auto row = [&](float y, style::Mark mark, const wchar_t *name, const wchar_t *path) {
                    style::mark(s, mark, 27, y, colors.accent, colors.well);
                    s.text(52, y, name, ui::surface_style::secondary, colors.text, true);
                    s.text(124, y, path, ui::font::detailPixels, colors.muted, false,
                           DWRITE_TEXT_ALIGNMENT_LEADING, w-140, 12);
                };
                row(h/4, style::Mark::Archive, L"ROMs", romExample.c_str());
                row(3*h/4, style::Mark::Save, L"Saves", saveExample.c_str());
            })) return true;
            RECT r = item.rcItem;
            const auto value = field(window, Example);
            DrawTextW(item.hDC, value.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
            return true;
        }
        auto value = field(window, id);
        if (id == Error && value.empty()) {
            label(item, L"Each game revision has its own saves. Newer versions inherit progress.", colors.muted, false);
            return true;
        }
        if (!value.empty() && value.front() == L'&') value.erase(0, 1);
        label(item, value, id == Error ? colors.red : colors.text, id != Error);
        return true;
    }

    void refresh() {
        title = customPage ? L"Custom folders" : L"ROM and save folders";
        subtitle = customPage ? L"Leave a field blank to use its default folder."
            : L"Keep ROMs with the table and share saves across games of the same revision.";
        SetWindowTextW(window, title.c_str());
        SetDlgItemTextW(window, IDOK, customPage ? L"Save folders" : custom() ? L"Next" : L"Use defaults");
        SetDlgItemTextW(window, Error, L"");
        for (int id : {RomLabel, RomPath, RomBrowse, SaveLabel, SavePath, SaveBrowse, Error, Back})
            ShowWindow(GetDlgItem(window, id), customPage ? SW_SHOWNA : SW_HIDE);
        for (int id : {Intro, Example, Custom})
            ShowWindow(GetDlgItem(window, id), customPage ? SW_HIDE : SW_SHOWNA);
        ShowWindow(GetDlgItem(window, Move), !firstSetup && (customPage || !custom()) ? SW_SHOWNA : SW_HIDE);
        layout();
    }

    void advance() {
        if (!customPage && custom()) {
            customPage = true;
            refresh();
            SetFocus(GetDlgItem(window, RomPath));
            return;
        }
        if (customPage) {
            const auto roms = field(window, RomPath), saves = field(window, SavePath);
            for (int id : {RomPath, SavePath}) {
                const auto &value = id == RomPath ? roms : saves;
                const auto &original = id == RomPath ? draft.roms : draft.saves;
                if (value.empty() || value == original) continue;
                std::error_code ec;
                const std::filesystem::path path(value);
                if (!path.is_absolute() || value.find_first_of(L"\r\n") != std::wstring::npos ||
                    !std::filesystem::is_directory(path, ec)) {
                    SetDlgItemTextW(window, Error, id == RomPath
                        ? L"Enter an existing ROM folder, or leave it empty." : L"Enter an existing save folder, or leave it empty.");
                    SetFocus(GetDlgItem(window, id));
                    return;
                }
            }
            draft.roms = roms;
            draft.saves = saves;
        } else {
            draft.roms.clear();
            draft.saves.clear();
        }
        draft.moveExisting = !firstSetup && IsDlgButtonChecked(window, Move) == BST_CHECKED;
        accepted = true;
        DestroyWindow(window);
    }

    void command(int id) override {
        switch (id) {
        case Custom: refresh(); break;
        case Back:
            customPage = false;
            refresh();
            SetFocus(GetDlgItem(window, Custom));
            break;
        case RomBrowse: case SaveBrowse: {
            const bool rom = id == RomBrowse;
            const int edit = rom ? RomPath : SavePath;
            auto path = browse(window, rom ? L"Choose the parent folder for Kiki ROMs" :
                               L"Choose the parent folder for Kiki saves", field(window, edit));
            if (!path.empty()) {
                SetDlgItemTextW(window, edit, path.c_str());
                SetDlgItemTextW(window, Error, L"");
            }
            break;
        }
        case IDOK: advance(); break;
        }
    }
};

HWND create(HWND owner, Dialog &s) {
    HWND window = s.open(owner, windowClass, L"ROM and save folders", s.firstSetup ? 374 : 412);
    if (!window) return nullptr;
    s.add(L"STATIC", L"SPIKE 2 example for Deadpool.vpx", SS_OWNERDRAW, Intro);
    const auto example = std::wstring(L"ROMs: ") + s.romExample + L"\r\nSaves: " + s.saveExample;
    s.add(L"STATIC", example.c_str(), SS_OWNERDRAW, Example);
    s.add(L"BUTTON", L"Choose custom folders for new games", WS_TABSTOP | BS_AUTOCHECKBOX, Custom);
    CheckDlgButton(window, Custom, !s.draft.roms.empty() || !s.draft.saves.empty() ? BST_CHECKED : BST_UNCHECKED);
    const auto row = [&](const wchar_t *name, int label, int path, int button, const std::wstring &value) {
        s.add(L"STATIC", name, SS_OWNERDRAW, label);
        HWND edit = s.add(L"EDIT", value.c_str(), WS_TABSTOP | ES_AUTOHSCROLL, path);
        SendMessageW(edit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(path == SavePath ? L"Shared Kiki saves" : L"Beside each table"));
        s.add(L"BUTTON", L"Browse...", WS_TABSTOP, button);
    };
    row(L"&ROM folder", RomLabel, RomPath, RomBrowse, s.draft.roms);
    row(L"&Save folder", SaveLabel, SavePath, SaveBrowse, s.draft.saves);
    s.add(L"STATIC", L"", SS_OWNERDRAW, Error);
    s.add(L"BUTTON", L"Also move existing Kiki table folders", WS_TABSTOP | BS_AUTOCHECKBOX, Move);
    s.add(L"BUTTON", L"Back", WS_TABSTOP, Back);
    s.add(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
    s.add(L"BUTTON", L"", WS_TABSTOP, IDOK);
    s.refresh();
    return window;
}
} // namespace

bool show(HWND owner, const std::wstring &palette, bool firstSetup, Locations &locations, const Browse &browse) {
    Dialog s(locations, browse, firstSetup);
    s.brushes.update(palette);
    if (!create(owner, s)) return false;
    s.run(owner, Custom);
    if (s.accepted) locations = std::move(s.draft);
    return s.accepted;
}
} // namespace kiki::gadget_app::storage_dialog

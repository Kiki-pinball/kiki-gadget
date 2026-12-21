#include "VpsPanel.h"
#include "TablePermissions.h"
#include "modules/launchpad/table_permissions/TablePermissions.h"
#include "platform/windows/dialogs/Notice.h"
#include "platform/windows/dialogs/TextEntryDialog.h"
#include <algorithm>
#include <map>

namespace kiki::gadget_app::vps_ui {
namespace {
namespace permissions = native::table_permissions;
namespace entry = native::text_entry;

struct PermissionsDialog final : Panel {
    enum { Source = 9510, Plan, Add, Previous, Next, Done, FirstRow = 9530 };
    enum Column { Check, Note, Message, Remove, Columns };
    static constexpr int top = 250, rowHeight = 50;
    const size_t pageSize;
    Release release;
    permissions::Store store;
    permissions::Checklist list;
    std::map<std::wstring, RequestDraft> drafts;
    bool readable = false;
    size_t first = 0;

    PermissionsDialog(const std::filesystem::path &directory, const std::wstring &scheme, const Release &item)
        : Panel(directory, scheme, 760, 346 + rowHeight *
                std::clamp<int>(item.authors.size()+item.parentAuthors.size(), 3, 7)),
          pageSize((height-346) / rowHeight), release(item) {
        title = L"Table permissions";
        release.page = feedback::communityPage(item.page.url);
    }

    void setup() override {
        readable = store.load(config, release, list);
        if (!readable) list.includeCredits(release);
        initial = readable ? (list.people.empty() ? Add : Plan) : Source;
    }

    size_t visible() const { return std::min<size_t>(pageSize, list.people.size() - first); }
    void arrange() override {
        button(Source, release.page.url.empty() ? L"Open VPS" : L"Original release",
               {538, 16, 154, 36}, Look::Link, Icon::None, Icon::Open);
        button(Plan, list.plan.empty() ? L"Add plan" : L"Edit plan", {592, 110, 126, 38},
               Look::Outline, Icon::Pencil, Icon::None, readable);
        button(Add, L"Add contributor", {579, 190, 157, 38}, Look::Normal, Icon::None, Icon::None, readable);
        for (int i = 0; i < static_cast<int>(visible()); ++i) {
            const auto &person = list.people[first+i];
            const int base = FirstRow + Columns*i, y = top + rowHeight*i;
            const bool manual = person.credit == permissions::Credit::Manual;
            const auto label = person.credit == permissions::Credit::BaseTable
                ? person.name + L"  ·  Base table" : person.name;
            button(base + Check, label, {40, y+5, manual ? 282 : 319, 40},
                   Look::Check, Icon::None, Icon::None, readable);
            SendMessageW(control(base + Check), BM_SETCHECK, person.approved ? BST_CHECKED : BST_UNCHECKED, 0);
            if (manual)
                button(base + Remove, L"Remove " + person.name, {326, y+8, 32, 34},
                       Look::Tool, Icon::Close, Icon::None, readable);
            button(base + Note, person.note.empty() ? L"Add note" : L"View note",
                   {486, y+8, 100, 34}, Look::Link, Icon::None, Icon::None, readable);
            button(base + Message, L"Message", {598, y+7, 122, 36}, Look::Normal, Icon::Comment);
        }
        if (list.people.size() > pageSize) {
            button(Previous, L"Previous", {24, height-62, 108, 38}, Look::Normal, Icon::Back, Icon::None, first != 0);
            button(Next, L"Next", {262, height-62, 86, 38}, Look::Normal, Icon::None, Icon::None,
                   first + visible() < list.people.size());
        }
        button(Done, L"Done", {610, height-66, 126, 44}, Look::Primary);
    }

    void draw(Surface2D &s) override {
        const auto count = list.people.size(), approved = list.approved();
        s.text(24, 34, title, style::title, colors.text, true);
        s.text(24, 68, joined({release.title, release.description()}), 16, colors.muted,
               false, DWRITE_TEXT_ALIGNMENT_LEADING, width-48);
        s.box(24, 91, 712, 76, colors.group, 10, colors.line);
        s.text(42, 115, L"Planned changes", 17, colors.text, true);
        s.text(42, 142, list.plan.empty() ? L"Describe the change and where you plan to share it." :
               permissions::displayName(list.plan), 15, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, 528);
        s.text(24, 195, L"Written permission", 19, colors.text, true);
        if (readable && count) {
            const auto progress = std::to_wstring(approved) + L" of " + std::to_wstring(count) + L" received";
            s.text(215, 195, progress, 15, approved == count ? colors.green : colors.accent, true);
        }
        s.text(24, 222, L"Check the original credits and add anyone missing from VPS.", 15, colors.muted);
        s.box(24, top, 712, pageSize*rowHeight, colors.well, 9, colors.line);
        if (count == 0) {
            const auto center = top + pageSize*rowHeight/2.f;
            s.text(380, center-15, L"VPS has no author credits for this release.", 18, colors.text,
                   true, DWRITE_TEXT_ALIGNMENT_CENTER);
            s.text(380, center+15, L"Use Add contributor to start the checklist from the original credits.",
                   15, colors.muted, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        for (int i = 0; i < static_cast<int>(visible()); ++i) {
            const auto &person = list.people[first+i];
            const float y = static_cast<float>(top + rowHeight*i);
            if (i) s.line(40, y, 720, y, colors.line, 1);
            s.text(368, y+25, !readable ? L"Unknown" : person.approved ? L"Received" : L"Pending",
                   14, person.approved ? colors.green : colors.muted, person.approved);
        }
        s.text(24, height-81, readable ? L"Keep each reply. Check a name only after you receive written permission."
                : L"Couldn’t read the saved checklist. Changes are disabled to protect your records.",
               14, readable ? colors.muted : colors.red);
        if (count > pageSize) {
            const auto range = std::to_wstring(first+1) + L"–" + std::to_wstring(first+visible()) +
                               L" of " + std::to_wstring(count);
            s.text(197, height-43, range, 14, colors.text, true, DWRITE_TEXT_ALIGNMENT_CENTER, 116);
        }
        if (readable) s.text(592, height-44, L"Saved on this computer", 14, colors.muted,
                             false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    bool save(permissions::Checklist next) {
        if (!store.save(next)) {
            layout();
            native::notice::show(window, L"Couldn’t save this change. Reopen the checklist to load the latest "
                L"record and check that Gadget can write to its settings folder.", title.c_str(), MB_OK | MB_ICONWARNING);
            return false;
        }
        list = std::move(next);
        if (first && first >= list.people.size()) first -= pageSize;
        layout();
        return true;
    }

    void editPlan() {
        entry::Options options;
        options.acceptLabel = L"Save plan";
        options.multiline = true;
        options.textLimit = 1500;
        options.detail = L"Explain the changes and how you plan to share them. Gadget includes this text in each request.";
        std::wstring plan;
        if (!entry::show(window, title, L"What would you like to change?", list.plan, &plan,
                         native::tool_theme::dialogForPalette(palette), options) || plan == list.plan) return;
        if ((list.approved() || !drafts.empty()) && native::notice::show(window,
                L"Changing the plan will clear the checks and message drafts for the old plan. "
                L"Your notes will stay. Change the plan?", title.c_str(),
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
        auto next = list;
        next.changePlan(plan);
        if (save(std::move(next))) drafts.clear();
    }

    void addPerson() {
        entry::Options options;
        options.acceptLabel = L"Add contributor";
        options.problemWith = [this](const std::wstring &name) -> std::wstring {
            if (permissions::displayName(name).empty()) return L"Enter a name.";
            return list.contains(name) ? L"This name is already on the checklist." : L"";
        };
        std::wstring name;
        if (!entry::show(window, title, L"Contributor’s name or forum username", {}, &name,
                         native::tool_theme::dialogForPalette(palette), options)) return;
        auto next = list;
        if (next.add(name) && save(std::move(next))) {
            first = ((list.people.size()-1) / pageSize) * pageSize;
            layout();
            focus(FirstRow + static_cast<int>(visible()-1)*Columns + Message);
        }
    }

    void editNote(size_t index) {
        entry::Options options;
        options.acceptLabel = L"Save note";
        options.multiline = true;
        options.textLimit = 1500;
        options.detail = L"Record dates, conditions or where you saved the reply. This note stays here and is never included in requests.";
        options.problemWith = [](const std::wstring &) { return std::wstring(); };
        auto next = list;
        auto &person = next.people[index];
        if (entry::show(window, L"Private note", person.name, list.people[index].note, &person.note,
                        native::tool_theme::dialogForPalette(palette), options)) save(std::move(next));
    }

    void command(int id, int notification) override {
        if (notification != BN_CLICKED) return;
        if (id == Done || id == IDOK) { DestroyWindow(window); return; }
        if (id == Source) openSite(window, release.page.url.empty() ? native::backglass::kVpsSpreadsheetUrl : release.page.url);
        else if (id == Plan && readable) editPlan();
        else if (id == Add && readable) addPerson();
        else if (id == Previous || id == Next) {
            if (id == Previous && first) first -= pageSize;
            if (id == Next && first+visible() < list.people.size()) first += pageSize;
            layout();
            focus(FirstRow + static_cast<int>(Message));
        } else if (id >= FirstRow && id < FirstRow + Columns*static_cast<int>(visible())) {
            const auto index = first + (id - FirstRow) / Columns;
            const int action = (id - FirstRow) % Columns;
            const auto &person = list.people[index];
            if (action == Message)
                makePermissionRequest(palette, release, person.name, list.plan, &drafts[person.name])->open(window);
            else if (readable && action == Check) {
                auto next = list;
                next.people[index].approved = SendMessageW(control(id), BM_GETCHECK, 0, 0) == BST_CHECKED;
                save(std::move(next));
            } else if (readable && action == Note) editNote(index);
            else if (readable && action == Remove && person.credit == permissions::Credit::Manual &&
                     native::notice::show(window, (L"Remove " + person.name + L" and their note from this checklist?").c_str(),
                                          title.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
                auto next = list;
                const auto name = person.name;
                if (next.remove(index) && save(std::move(next))) {
                    drafts.erase(name);
                    focus(Add);
                }
            }
        }
    }
};
}

std::unique_ptr<Panel> makeTablePermissions(const std::filesystem::path &config, const std::wstring &palette,
                                            const Release &release) {
    return std::make_unique<PermissionsDialog>(config, palette, release);
}

void showTablePermissions(HWND owner, const std::filesystem::path &config, const std::wstring &palette,
                          const Release &release) {
    if (release.kind == feedback::Kind::Table) makeTablePermissions(config, palette, release)->open(owner);
}

} // namespace kiki::gadget_app::vps_ui

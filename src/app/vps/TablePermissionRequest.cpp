#include "VpsPanel.h"
#include "TablePermissions.h"
#include "modules/launchpad/table_permissions/PermissionContacts.h"
#include "modules/launchpad/table_permissions/TablePermissions.h"
#include "platform/windows/dialogs/TextEntryDialog.h"

namespace kiki::gadget_app::vps_ui {
namespace {
namespace permissions = native::table_permissions;
namespace entry = native::text_entry;
constexpr auto leading = DWRITE_TEXT_ALIGNMENT_LEADING;

struct RequestDialog final : Panel {
    enum { Find = 9610, Paste, Review, Edit, Copy, Compose, Back, Clear };
    const std::wstring author, body;
    RequestDraft *working;
    const bool hasPlan;
    const permissions::Recipient fallback;
    permissions::Recipient recipient, candidate;
    std::wstring result, hint;
    bool searched = false;

    RequestDialog(const std::wstring &scheme, const Release &release, const std::wstring &name,
                  const std::wstring &plan, RequestDraft *current)
        : Panel({}, scheme, 694, 602), author(name),
          body(current && current->message ? *current->message : permissions::draft(release, name, plan)),
          working(current), hasPlan(!plan.empty()),
          fallback(permissions::defaultRecipient(release.page.url)), recipient(fallback) {
        title = L"Request permission";
        if (working && !working->profile.empty()) {
            auto contact = permissions::fromProfile(working->profile);
            if (contact.addressed()) {
                recipient = std::move(contact);
                hint = L"Using the profile from your draft. Check the account before sending.";
            }
        }
    }

    void setup() override {
        auto edit = add(L"EDIT", body.c_str(), WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN |
                        ES_AUTOVSCROLL | WS_VSCROLL, Edit);
        SendMessageW(edit, EM_SETLIMITTEXT, 8000, 0);
        SendMessageW(edit, EM_SETSEL, 0, 0);
        initial = recipient.addressed() ? Review : Find;
    }

    void destroy() override {
        if (working && control(Edit)) {
            working->message = text(Edit);
            working->profile = recipient.profile;
        }
    }

    void status(const std::wstring &value) override {
        hint = value;
        redraw();
    }

    bool hasMessage() const { return text(Edit).find_first_not_of(L" \t\r\n") != std::wstring::npos; }

    void arrange() override {
        button(Find, L"Find on VPUniverse", {24, 102, 196, 38}, Look::Normal, Icon::Search,
               Icon::None, !permissions::memberSearch(author).empty());
        button(Paste, L"Use profile link", {232, 102, 156, 38});
        if (recipient.addressed()) {
            button(Review, L"View profile", {411, 103, 136, 36}, Look::Link, Icon::None, Icon::Open);
            button(Clear, L"Clear", {596, 103, 74, 36}, Look::Plain);
        }
        showControl(Edit, {26, 227, 642, 234});
        button(Back, L"Back", {24, 536, 108, 42}, Look::Normal, Icon::Back);
        button(Copy, L"Copy only", {290, 536, 136, 42}, Look::Normal, Icon::None, Icon::None, hasMessage());
        button(Compose, L"Copy & open DM", {438, 536, 232, 42}, Look::Primary, Icon::Copy, Icon::Open, hasMessage());
    }

    void draw(Surface2D &s) override {
        s.text(24, 34, title, 26, colors.text, true);
        s.text(24, 74, L"To  ·  " + author, 18, colors.text, true, leading, 646, 14);
        auto line = hint;
        if (busy) line = closing ? L"Closing after the search finishes…" : L"Looking up this name on VPUniverse…";
        else if (line.empty()) line = permissions::memberName(author) == author
            ? L"Find a public profile or paste a VPUniverse or VPForums profile link."
            : L"VPW is listed as VPinWorkshop on VPUniverse. Check the team profile before sending.";
        s.text(24, 162, line, 15, recipient.addressed() ? colors.accent : colors.muted, false, leading, 646, 13);
        s.text(24, 201, L"Your message", 17, colors.text, true);
        s.text(670, 201, hasPlan ? L"Edit before copying" : L"Describe your change before copying",
               14, colors.muted, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
        s.box(24, 225, 646, 238, colors.well, 7, colors.line);
        const std::wstring site = recipient.site();
        const auto destination = recipient.addressed()
            ? L"Opens " + site + L" for member #" + recipient.memberId + L". Check the recipient before sending."
            : L"Opens a blank " + site + L" message. Choose the recipient yourself.";
        s.text(24, 485, destination, 15, colors.text, true, leading, 646, 13);
        s.text(24, 508, result.empty() ? L"Sign in if asked, then paste and send on the site. Gadget never sends messages." : result,
               14, result.empty() ? colors.muted : colors.accent, false, leading, 646, 13);
    }

    void search() {
        result.clear();
        start([this] {
            searched = permissions::findMember(author, cancelled, candidate);
        }, [this] {
            recipient = candidate.addressed() ? candidate : fallback;
            if (candidate.addressed()) hint = L"Found “" + permissions::memberName(author) +
                L"” on VPUniverse. Check the profile before sending.";
            else hint = searched ? L"No single exact match. Use a profile link or choose the recipient on the site."
                                 : L"Search unavailable. Use a profile link or choose the recipient on the site.";
            layout();
            focus(candidate.addressed() ? Review : Paste);
        });
        redraw();
    }

    void profile() {
        entry::Options options;
        options.acceptLabel = L"Use profile";
        options.detail = L"Paste the public VPUniverse or VPForums profile URL for this contributor. "
                          L"Check that the account belongs to the right person.";
        options.textLimit = 2048;
        options.problemWith = [](const auto &link) -> std::wstring {
            if (permissions::fromProfile(link).addressed()) return {};
            return L"Use a public HTTPS profile link from VPUniverse or VPForums.";
        };
        std::wstring value;
        if (!entry::show(window, L"Choose a recipient", author, recipient.profile, &value,
                         native::tool_theme::dialogForPalette(palette), options)) return;
        recipient = permissions::fromProfile(value);
        hint = L"Using your profile link. Verify the account before sending.";
        result.clear();
        layout();
        focus(Review);
    }

    void copy(bool open) {
        if (!hasMessage()) return;
        if (!copyDraft(window, text(Edit))) {
            SendMessageW(control(Edit), EM_SETSEL, 0, -1);
            focus(Edit);
            result = L"Couldn’t copy. Press Ctrl+C or try again.";
        } else if (!open) result = L"Copied. Paste the request into the contributor’s preferred messaging service.";
        else if (openSite(window, recipient.composer()))
            result = L"Copied. Check the recipient, paste your request and send it on the site.";
        else result = L"Your draft is on the clipboard. Try opening the site again.";
        redraw();
    }

    void command(int id, int notification) override {
        if (id == Edit && notification == EN_CHANGE && ready) {
            result.clear();
            EnableWindow(control(Copy), hasMessage());
            EnableWindow(control(Compose), hasMessage());
            redraw();
        } else if (notification == BN_CLICKED) {
            if (id == Find) search();
            else if (id == Paste) profile();
            else if (id == Clear) {
                recipient = fallback;
                hint.clear();
                result.clear();
                layout();
                focus(Find);
            } else if (id == Review && recipient.addressed()) openSite(window, recipient.profile);
            else if (id == Copy || id == Compose) copy(id == Compose);
            else if (id == Back) DestroyWindow(window);
        }
    }
};
}

std::unique_ptr<Panel> makePermissionRequest(const std::wstring &palette, const Release &release,
                                             const std::wstring &author, const std::wstring &plan,
                                             RequestDraft *working) {
    return std::make_unique<RequestDialog>(palette, release, author, plan, working);
}

} // namespace kiki::gadget_app::vps_ui

#pragma once

#include "modules/launchpad/backglass/VpsDatabase.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace kiki::native::vps_feedback {

// Schema 1 stores these IDs on disk. ID 3 is retired and must never be reused.
enum class Kind { Table = 0, Backglass = 1, Topper = 2, Rom = 4 };
enum class Action { Page, Rate, Comment };
enum class Mode { On, Snoozed, Done, Off };
inline constexpr unsigned interval = 3;
const wchar_t *noun(Kind kind);

// Only public release pages can become destinations. Separate these from
// transfer URLs, which may be short lived or contain private download keys.
struct Page {
    std::wstring url, site;
    bool hasTabs() const;
    std::wstring link(Action action) const;
};
Page communityPage(std::wstring_view source);

struct Release {
    Kind kind = Kind::Table;
    std::wstring gameId, fileId, title, version;
    std::vector<std::wstring> authors;
    Page page;
    std::wstring thumbnail;  // cache lookup only, never a transfer URL
    std::vector<std::wstring> parentAuthors{};  // original works, for the permissions checklist
    std::wstring creator() const;
    std::wstring credit() const;
    std::wstring description() const;
    bool same(const Release &other) const;
};
Release describe(Kind kind, const backglass::BackglassOption &row);

struct Attachment {
    std::wstring table, file, revision;
};
struct Entry {
    Release release;
    std::vector<Attachment> attached;
    unsigned plays = 0, next = interval;
    Mode mode = Mode::On;
    bool active() const;
    bool due() const;
    std::wstring status() const;
    void set(Mode choice);
};
struct Library {
    std::vector<Entry> entries;
    const Entry *find(const Release &release) const;
    size_t dueCount() const;
    // Reinstalling a release only refreshes its file association. Never
    // undo acknowledgement, snooze or opt-out in the course of an update.
    bool attach(const Release &release, const Attachment &file, bool remind);
    bool choose(const Release &release, Mode choice);
    bool play(const std::wstring &table, std::vector<Release> &prompt);
};

bool read(const std::filesystem::path &config, Library &library);
bool change(const std::filesystem::path &config, const std::function<bool(Library &)> &edit);
bool downloaded(const std::filesystem::path &config, const Release &release,
                const std::wstring &table, const std::wstring &installed, bool remind);

// A play belongs to the path actually passed to VPX, even if the selection
// changes while the player is running. Editors and failed loads never count.
struct Session {
    std::wstring table;
    std::uint64_t started = 0;
    bool needsConnection = false, connected = false;
    void begin(const std::wstring &path, bool editor, bool monitored, std::uint64_t now);
    std::wstring finish(bool normalExit, std::uint64_t now);
};
} // namespace kiki::native::vps_feedback

#define NOMINMAX
#include "VpsFeedback.h"
#include "platform/windows/FileRevision.h"
#include <algorithm>
#include <utility>

namespace kiki::native::vps_feedback {
namespace {
bool samePath(const std::wstring &left, const std::wstring &right) {
    return !left.empty() && !right.empty() &&
        CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
}
}

bool Entry::active() const {
    return (mode == Mode::On || mode == Mode::Snoozed) && !release.page.url.empty() &&
           !attached.empty();
}
bool Entry::due() const { return active() && plays >= next; }

std::wstring Entry::status() const {
    if (mode == Mode::Done) return L"Feedback left";
    if (release.page.url.empty()) return L"Credits only";
    if (attached.empty()) return L"No longer installed";
    if (mode == Mode::Off) return L"Reminders off";
    if (due()) return L"Reminder due";
    return (mode == Mode::Snoozed ? L"Snoozed for " : L"Reminder in ") +
           std::to_wstring(next - plays) + (next - plays == 1 ? L" play" : L" plays");
}
void Entry::set(Mode choice) {
    mode = choice;
    next = plays + interval;
}

const Entry *Library::find(const Release &release) const {
    for (const auto &entry : entries) if (entry.release.same(release)) return &entry;
    return nullptr;
}
size_t Library::dueCount() const {
    return std::count_if(entries.begin(), entries.end(), [](const Entry &e) { return e.due(); });
}

bool Library::attach(const Release &release, const Attachment &file, bool remind) {
    if (release.fileId.empty() || release.title.empty() || file.table.empty() ||
        file.file.empty() || file.revision.empty()) return false;
    Entry *existing = nullptr;
    for (auto &entry : entries) {
        const bool sameRelease = entry.release.same(release);
        if (sameRelease) existing = &entry;
        auto &files = entry.attached;
        files.erase(std::remove_if(files.begin(), files.end(), [&](const Attachment &before) {
            return (sameRelease && samePath(file.table, before.table)) ||
                   (samePath(before.file, file.file) && (file.revision != before.revision || !sameRelease));
        }), files.end());
    }
    if (existing) {
        existing->release = release;
        existing->attached.insert(existing->attached.begin(), file);
    } else {
        Entry entry{release, {file}};
        if (!remind || release.page.url.empty()) entry.set(Mode::Off);
        entries.insert(entries.begin(), std::move(entry));
    }
    return true;
}

bool Library::choose(const Release &release, Mode choice) {
    for (auto &entry : entries) if (entry.release.same(release)) {
        entry.set(choice);
        return true;
    }
    return false;
}

bool Library::play(const std::wstring &table, std::vector<Release> &prompt) {
    bool changed = false;
    for (auto &entry : entries) {
        if (!entry.active()) continue;
        auto &files = entry.attached;
        const auto match = std::find_if(files.begin(), files.end(), [&](const Attachment &file) {
            return samePath(table, file.table);
        });
        if (match == files.end()) continue;
        changed = true;
        if (fileRevisionToken(match->file) != match->revision) {
            files.erase(match);
            continue;
        }
        ++entry.plays;
        // Closing a prompt leaves it due in the library, but waits another
        // three plays before interrupting the player again.
        if (entry.due() && (entry.plays - entry.next) % interval == 0)
            prompt.push_back(entry.release);
    }
    return changed;
}

bool downloaded(const std::filesystem::path &config, const Release &release,
                const std::wstring &table, const std::wstring &installed, bool remind) {
    if (table.empty() || installed.empty()) return false;
    const Attachment file{table, installed, fileRevisionToken(installed)};
    if (file.revision.empty()) return false;
    return change(config, [&](Library &library) { return library.attach(release, file, remind); });
}

void Session::begin(const std::wstring &path, bool editor, bool monitored, std::uint64_t now) {
    table = editor ? std::wstring() : path;
    started = now;
    needsConnection = monitored;
    connected = false;
}

std::wstring Session::finish(bool normalExit, std::uint64_t now) {
    auto played = std::exchange(table, {});
    // Standard VPX has no Kiki handshake. Ignore immediate exits (for
    // example a load error) as well as editor invocations and crashes.
    if (!normalExit || (needsConnection ? !connected : now < started + 30'000)) return {};
    return played;
}
} // namespace kiki::native::vps_feedback

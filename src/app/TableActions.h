#pragma once
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace kiki::native { struct SystemLaunch; }

// Optional table actions. Each build links exactly one implementation; the
// public one offers none and reports every table as not linked.
namespace kiki::table_actions {

struct EnvironmentLess {
    bool operator()(const std::wstring &a, const std::wstring &b) const {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    }
};
using Environment = std::map<std::wstring, std::wstring, EnvironmentLess>;

struct Availability {
    bool linked = false, ready = false;
    std::wstring detail;
};

// Menu label for the preparation action, or nullptr when there is none.
const wchar_t *label();
// The preparation action runs in two steps so the UI thread never waits for
// file checks. choices() runs on a worker and may take seconds: it returns
// what the chooser offers, nullptr when cancelled, and throws on failure.
// choose() runs on the UI thread with that result and returns the task to run
// on the worker, or nothing when the user made no change.
struct Choices;
std::shared_ptr<const Choices> choices(const std::filesystem::path &data, const std::filesystem::path &player,
                                       const std::filesystem::path &table, const std::atomic<bool> &cancel);
std::function<std::wstring()> choose(HWND owner, const Choices &choices);
Availability availability(const std::filesystem::path &data, const std::filesystem::path &table,
                          const std::atomic<bool> &cancel);
bool lookup(const std::filesystem::path &data, const std::filesystem::path &table, bool protectedEditor,
            std::wstring &profile, std::wstring &error, const std::string &expected = {});
// On success, return the revision to recheck on the UI thread just before launch.
std::string prepare(const std::filesystem::path &data, const std::filesystem::path &plugin,
             const std::filesystem::path &table, const std::wstring &profile,
             std::filesystem::path &record, std::wstring &error);
// Fills a child's environment from a prepared launch record (may be empty).
void environment(Environment &values, const std::wstring &record);
// Lets the process started with a launch record hold it for as long as that
// process runs, so no later cleanup, by this or another run of the app,
// removes it meanwhile. Called while the process is still suspended; false
// with a reason vetoes the launch. Never throws.
bool lease(const std::filesystem::path &record, HANDLE process, std::wstring &error);
// Gives up a launch record from prepare() that no process uses any more: the
// launch was refused or cancelled, or the process it was made for ended.
// Never throws.
void discard(const std::filesystem::path &data, const std::filesystem::path &record);
// Removes what earlier launches left in the data folder. Runs on a worker at
// startup and stops early when cancelled. Never throws.
void sweep(const std::filesystem::path &data, const std::atomic<bool> &cancel);
// Describes a linked table for RuntimeHost::startSystem; throws on failure,
// also when cancelled() turns true during the preparation.
void systemLaunch(const std::filesystem::path &data, const std::filesystem::path &plugin,
                  const std::filesystem::path &table, kiki::native::SystemLaunch &launch,
                  const std::function<bool()> &cancelled = {});

}  // namespace kiki::table_actions

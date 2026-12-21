#pragma once
#include "modules/updates/download/UpdateProgress.h"
#include "modules/updates/policy/ReleaseVersion.h"
#include "modules/updates/sources/PipelineUpdate.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// An update the edition supplies itself, beside the public sources: for
// example an edition whose packages lie in a Shared Library folder, read
// with the user's own sign-in. Each build links exactly one implementation;
// the public one has none. Nothing here requests a public feed: those stay
// behind kiki::product::edition.publicUpdates.
namespace kiki::edition_update {
namespace fs = std::filesystem;
using Progress = native::update_progress::Notify;

struct Setup {
    fs::path data;        // the edition's data root
    fs::path executable;  // the running executable
    fs::path vpx;         // the selected VPX executable, empty when none
    // A membership the caller verified already; empty: the check verifies it.
    std::optional<bool> member;
    // Gadget's log, for what the update decides on its own (may be empty).
    std::function<void(const std::wstring &)> log;
};

struct Offer {
    bool checked = false;     // the source answered
    bool unfinished = false;  // an interrupted update waits to be finished or repaired
    std::string version;      // the version offered, empty when none
    std::wstring label;       // how the row names what is offered
    std::wstring file;        // the source's identity of the package
    std::string sha256;       // the package's SHA-256 as the source reports it
    std::uint64_t bytes = 0;
    std::wstring status;      // a short row text when nothing is offered
    std::wstring detail;      // the same in a sentence, for messages and logs
    // Something to apply: an unfinished update, or a version newer than the running copy.
    bool newer() const {
        return checked && !version.empty() &&
            (unfinished || native::update_policy::compareReleaseVersions(std::string_view(version),
                std::string_view(native::pipeline::installedVersion())) == native::update_policy::VersionOrder::Higher);
    }
};

struct Applied {
    bool ok = false;        // every step that could run now has run
    bool restart = false;   // the new executable waits for the restart that helper and journal describe
    bool replaced = false;  // files outside the executable changed
    std::wstring helper, journal;
    std::wstring message;   // why it stopped, or what needs attention
    bool runtimeAwaitingRestart() const {
        return ok && restart && replaced && !helper.empty() && !journal.empty();
    }
};

// What startup shows without network or hashing: an unfinished update of the
// edition's own source, and whether only the restart into it is missing.
struct Interrupted {
    bool unfinished = false;
    bool restart = false;
    std::wstring detail;
    bool probeInstalledRuntime = false;  // first start of a matched update for the selected VPX
};

// The Shared Library folder of the edition's own packages, named at build
// time (KIKI_UPDATE_FOLDER), or empty. Only an edition with its own update
// source reads it; the public editions ignore it.
inline const wchar_t *updateFolder() {
#ifdef KIKI_UPDATE_FOLDER
    return KIKI_UPDATE_FOLDER;
#else
    return L"";
#endif
}

// Whether this edition has its own update source.
bool available();
// Systems in the same package as the base runtime, in checklist order.
std::vector<std::wstring> additionalRuntimes();
// Runs on a worker. An unfinished update comes before any newer version.
// Never throws.
Offer check(const Setup &setup, const std::atomic<bool> &cancel);
// Runs on a worker while Gadget starts no game. Downloads or reuses the
// verified package and runs the steps that remain; the new executable is
// staged and its restart prepared before anything outside it changes.
// Never throws.
Applied apply(const Setup &setup, const Offer &offer, native::pipeline::GadgetUpdate &gadget,
              const std::wstring &id, const std::atomic<bool> &cancel, const Progress &progress);
// On the UI thread at startup. Never throws.
Interrupted interrupted(const Setup &setup);
// The one gate in front of every restart into a prepared application update:
// an edition with its own source allows it only when its update has done
// every step before the restart. Never throws.
bool restartAllowed(const Setup &setup);
// The edition's own VPX support: the plugin folder of the package this copy
// of Gadget came from, installed into the selected Visual Pinball instead of
// a public support package.
struct SupportSource {
    bool available = false;  // the edition installs its own support
    std::wstring folder;     // where the files come from, for the prompt
    std::wstring problem;    // why nothing can be installed now; empty when it can
};
struct SupportResult {
    bool ok = false;
    bool current = false;    // the selected Visual Pinball already holds these files
    bool offerUpdate = false;  // only an update of Gadget brings support for it
    std::vector<std::wstring> changedFiles, deferredCleanup;
    std::wstring identity;   // what was installed, for the update badge
    std::wstring message;    // on success: what was done and what needs attention
    std::wstring error;
};
// On the UI thread, quick: no hashing. Public: not available.
SupportSource supportSource(const Setup &setup);
// On a worker while Gadget starts no game. repair installs the files even
// when they are current. Never throws.
SupportResult installSupport(const Setup &setup, bool repair, const std::atomic<bool> &cancel,
                             const Progress &progress);
// On a worker: every decision and check of installSupport that changes
// nothing and downloads nothing, for a caller that must know before it
// changes anything else. Never throws.
SupportResult checkSupport(const Setup &setup, const std::atomic<bool> &cancel);

// Whether a prepared application update in this pending folder may be
// offered. An edition with its own source accepts only the one it prepared
// for its unfinished update. Never throws.
bool acceptsPrepared(const Setup &setup, const fs::path &pending);

}  // namespace kiki::edition_update

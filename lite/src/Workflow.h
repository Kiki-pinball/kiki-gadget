#pragma once

#include "modules/game_import/stern_download/SternDownloadPlan.h"
#include "modules/vpx/companion_files/LayoutFormat.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace kiki::lite {
namespace fs = std::filesystem;
using Layout = native::companion_files::LayoutFormat;
using Choice = native::stern_download::SternDownloadChoice;
using Image = native::stern::SdImage;

struct Task {
    std::atomic_bool cancelled{false};
    // Written by the worker and read only after joining it. Never replay a
    // partially installed table or a failed checksum as a network retry.
    bool downloadInterrupted = false;
#ifdef KIKI_KIT_UPDATES
    bool restarted = false;
#endif
    bool offerPinnedHost = false;
    std::function<void(unsigned, const std::wstring &, const std::wstring &)> update;
    bool report(unsigned percent, const std::wstring &message, const std::wstring &detail = {}) const {
        if (update) update(percent > 100 ? 100 : percent, message, detail);
        return !cancelled;
    }
};

struct Installation {
    fs::path executable;
    fs::path plugins;
    fs::path tables;
    Layout layout = Layout::ScoreView;
    bool hasKiki = false;
    std::wstring version;
};

// These calls never run the selected executable or edit its settings.
bool inspectHost(const fs::path &selected, Installation &host, std::wstring &error);
enum class HostSource { Latest, Pinned };
bool installHost(const fs::path &parent, Installation &host, Task &task, std::wstring &error,
                 HostSource source = HostSource::Latest);
bool installSupport(const fs::path &source, Installation &host, Task &task, std::wstring &error);
bool hasBundle();
bool installBundledSupport(Installation &host, Task &task, std::wstring &error);

// A signed offer captures the exact file the user reviewed. Both update
// sources stage inside an operation-owned folder and share the same checks.
struct UpdateOffer {
    std::string label;
    std::function<bool(const fs::path &, fs::path &, Task &, std::wstring &)> stage;
#ifdef KIKI_KIT_UPDATES
    std::string kitVersion{};
#endif
};
UpdateOffer localUpdate(const fs::path &source);
#ifdef _WIN32
bool checkSetupPackage(UpdateOffer &offer, Task &task, std::wstring &error);
bool installOnlineSupport(Installation &host, Task &task, std::wstring &error);
#endif
bool onlineUpdatesAvailable();
bool checkForUpdates(UpdateOffer &offer, Task &task, std::wstring &error);
bool updateSupport(const UpdateOffer &offer, Installation &host, bool &changed,
                   Task &task, std::wstring &error);
const wchar_t *hostSelectionHint();
std::wstring hostFolderName();

enum class Source { Download, Card };
struct Request {
    Source source = Source::Card;
    fs::path file;
    fs::path key;  // Optional, used only while reading an encrypted card.
    const Image *download = nullptr;
    std::wstring name;  // Empty uses the exact release in Gadget's catalog.
    fs::path librarySource; // Optional manual override.
    std::vector<std::wstring> libraryCandidates;
};

struct Table {
    fs::path folder;
    fs::path vpx;
    fs::path rom;
    std::string profile;
    bool catalogProfile = false;
    // The empty platform is reserved for pre-import Lite settings.
    std::string platform;
    std::string binary;  // Relative to an extracted root, empty for a ZIP.
    std::string stateName;
    std::string gameId() const { return profile.substr(0, profile.find('/')); }

};

std::vector<Table> findGames(const fs::path &folder, Task &task);
bool validLaunchInfo(const Table &game);
const std::vector<Choice> &downloads();
std::wstring suggestedName(const Image &image);
bool downloadCard(const Image &image, const fs::path &file, Task &task, std::wstring &error);
using CardTransfer = decltype(downloadCard);
bool addGame(const Installation &host, const Request &request, Table &result, Task &task,
             std::wstring &error, CardTransfer &transfer = downloadCard);
} // namespace kiki::lite

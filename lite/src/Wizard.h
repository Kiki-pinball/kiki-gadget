#pragma once

#include "RomPlayer.h"
#ifdef KIKI_LINUX_UPDATES
#include "LinuxUpdates.h"
#endif
#ifdef _WIN32
#include "Actions.h"
#include "Insider.h"
#include "DisplayShortcuts.h"
#include "MainWindow.h"
#endif
#include <map>

#include <FL/Fl_Double_Window.H>

#include <chrono>
#include <memory>
#include <thread>
#include <mutex>

class Fl_Hold_Browser;

#ifdef KIKI_LITE_MEMBER_UPDATES
namespace kiki::lite::members { struct Update; }
#endif
namespace kiki::lite::ui {
std::string showPath(const fs::path &file);
fs::path choose(const char *heading, bool folder = false, const char *filter = nullptr);
bool openFolder(const fs::path &folder);

struct SetupDialog {
    const char *title;
    bool folder;
    const char *label = nullptr;
    const char *pattern = nullptr;
};
fs::path chooseSetupPath(Fl_Window &owner, const SetupDialog &dialog);

class Wizard final : public Fl_Double_Window {
public:
    Wizard();
    ~Wizard() override;
#if defined(_WIN32) || defined(KIKI_LINUX_UPDATES)
    void show() override;
#endif

private:
    enum class Page { IC, ICNew, ICEdit, ICOptions, ICRecover, Shortcuts, Welcome, Install, Folders, Home, Update, Actions, Games, Versions, Game, Sources, Catalog, Review, Busy, Success, Error
#ifdef KIKI_LITE_MEMBER_UPDATES
        , Members
#endif
    };
#ifdef KIKI_LITE_MEMBER_UPDATES
    std::shared_ptr<members::Update> memberUpdate_;
    void membersPage();
    void checkMembers();
#endif
    friend struct ScreenTest;
    explicit Wizard(fs::path preferences);
    const fs::path preferences_;
    std::function<decltype(chooseSetupPath)> setupPicker_ = chooseSetupPath;
    using Work = std::function<bool(Task &, std::wstring &)>;

    struct Job {
        using Clock = std::chrono::steady_clock;
        Clock::time_point started = Clock::now(), changed = started;
        Task task;
        Work work;
        std::thread worker;
        std::mutex mutex;
        unsigned percent = 0;
        std::wstring phase, detail;
        std::atomic_bool finished = false;
        bool success = false;
        std::wstring error;
        std::string heading;
        Page back, next;
    };

    void positionContent();
    void resize(int x,int y,int w,int h) override;
    void go(Page page);
    void welcome();
    void install();
    void home();
    void choosePlugin();
    void update();
#ifdef _WIN32
    MainWindow mainWindow_;
    DisplayShortcuts displays_;
    Fl_Group *caption_ = nullptr;
    void caption();
    void shortcuts();
    void configureShortcut(int row);
    void saveShortcuts(DisplayShortcuts::Rows rows);
    void insider();
    void icEditor(bool create);
    void icOptions();
    void icArtwork(bool avatars);
    void icRecover();
    void icCommit(Insider profiles, bool login = false);
    InsiderPanel ic_;
    std::vector<native::ic::recovery::Candidate> recoveries_;
    void actionsButton();
    void checkUpdates();
    void actionsPage();
    struct UpdateProbe {
        Task task;
        actions::Build app;
        actions::RuntimeCheck runtime;
        std::atomic_bool finished{false};
    };
    std::shared_ptr<UpdateProbe> probe_;
    static void monitorUpdates(void *data);
    void scheduleUpdates(double delay);
    void stopMonitor();
    void updateNotice(actions::Availability app, actions::RuntimeStatus runtime);
    void syncNotice(Page page);
    Fl_Widget *updateBadge_ = nullptr;
    fs::path monitoredRoot_;
    bool appPending_=false, runtimePending_=false;
    actions::RuntimeCheck runtimeCheck_;
    actions::Build actionBuild_;
    actions::VpxBuild vpxBuild_;
    std::unique_ptr<actions::Download> actionFiles_;
    bool packageApplied_ = false;
    bool offerPinned_ = false;
#elif defined(KIKI_LINUX_UPDATES)
    struct LinuxProbe {
        Task task;
        linux_updates::Check result;
        fs::path plugins;
        std::atomic_bool finished{false};
    };
    std::shared_ptr<LinuxProbe> linuxProbe_;
    linux_updates::Check linuxCheck_;
    std::unique_ptr<linux_updates::Download> linuxFiles_;
    Fl_Widget *linuxBadge_ = nullptr;
    bool linuxAppPending_ = false, linuxSupportPending_ = false;
    void linuxNotice(const linux_updates::Check &check);
    static void monitorLinux(void *data);
    void scheduleLinux(double delay);
    void stopLinux();
    void checkLinux();
    void linuxPage();
#endif
    void checkPlugin();
    void games();
    void versions();
    class GameView;
    GameView *gameView_ = nullptr;
    void linkGame(const Table &game);
    enum class GameSource { TableFolder, RomFolder, RomZip };
    void chooseGame(GameSource source);
    void sources();
    void catalog();
    void populate(Fl_Hold_Browser &list);
    void selectCard(Fl_Hold_Browser &list);
    void chooseHost();
    void chooseParent();
    void folders();
    void openGuide();
    void review();
    void busy();
    void refreshProgress(bool complete);
    void success();
    void error();
    void back(Page page);
    void fail(const std::wstring &reason);
    void save();
    void close();
    void start(std::string heading, Page next, Work work);
    static void poll(void *data);
    static void watchPlayers(void *data);
    std::map<std::string,PlayerProcess> players_;

    Page page_ = Page::Welcome;
    Page previous_ = Page::Welcome;
    Fl_Group *screen_ = nullptr;
    Installation host_;
    UpdateOffer offer_;
    bool updated_ = false;
    bool changed_ = false;
    Request request_;
    Table table_;
    std::vector<Table> games_, candidates_;
    std::size_t selection_ = 0;
    bool gameSaved_ = true;
    fs::path parent_;
    Installation pendingHost_;
    std::function<void()> retry_;
    Fl_Widget *selectionName_ = nullptr;
    Fl_Widget *selectionVersion_ = nullptr;
    Fl_Widget *selectionSize_ = nullptr;
    Fl_Widget *selectionKey_ = nullptr;
    Fl_Widget *catalogNext_ = nullptr;
    std::string search_;
    std::vector<const Image *> results_;
    std::wstring problem_;
    std::unique_ptr<Job> job_;
    Fl_Widget *phaseText_ = nullptr;
    Fl_Widget *detailText_ = nullptr;
    Fl_Widget *elapsedText_ = nullptr;
    Fl_Widget *waitingText_ = nullptr;
    Fl_Widget *percentText_ = nullptr;
    Fl_Widget *cancel_ = nullptr;
    unsigned percent_ = 0;
    std::string phase_, detail_, elapsed_, waiting_;
    bool closing_ = false;
    bool saved_ = true;
};
} // namespace kiki::lite::ui

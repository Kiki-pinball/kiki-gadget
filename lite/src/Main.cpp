#include "ErrorLog.h"
#include "Strings.h"
#include "Widgets.h"
#include <FL/Fl.H>

#ifdef _WIN32
#include "Actions.h"
#include <FL/filename.H>
#include <FL/platform.H>
#include <shellapi.h>
#include <string_view>

static int run() {
    using namespace kiki::lite;
    // A previous Lite release starts this EXE to complete its verified swap.
    // No other Windows entry point should reach the wizard or ROM player.
    int count = 0;
    auto **args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return 1;
    const std::wstring previous = count == 3 && std::wstring_view(args[1]) == L"--after-lite-update"
        ? args[2] : L"";
    LocalFree(args);
    if (!previous.empty()) actions::finishRestart(previous);

    errors::context("Windows retirement notice");
    ui::theme();
    Fl_Double_Window window(612, 244, strings::windowTitle);
    window.color(ui::paper);
    ui::dialogHeader(window.w(), strings::retiredTitle, strings::retiredDetail);
    const int inner = window.w() - 2 * ui::left;
    ui::text(ui::left, 99, inner, 70, strings::retiredNext, 16, ui::ink, false, true);
    ui::rule(ui::left, 178, inner);
    auto *exit = ui::button(ui::left, 192, 100, strings::exitLite, [&] { window.hide(); });
#ifndef KIKI_LITE_MEMBER_UPDATES
    ui::button(window.w() - ui::left - 228, 192, 228, strings::downloadFull, [&] {
        if (fl_open_uri(strings::fullDownloadUrl)) window.hide();
        else ui::showAlert(strings::browserFailed);
    }, ui::Style::Primary, ui::Symbol::Download);
#endif
    window.end();
    window.resizable(nullptr);
    ui::showWindow(window);
    exit->take_focus();
    return Fl::run();
}
#else
#include "RomPlayer.h"
#include "Wizard.h"
#include "core/ProductEdition.h"
#include <FL/fl_ask.H>
#include <cstdio>
#ifdef KIKI_KIT_UPDATES
#include "KitUpdate.h"
#endif
#ifdef KIKI_LINUX_UPDATES
#include "Platform.h"
#endif

static int run(int count, char **args) {
    std::vector<std::string> command(args,args+count);
#ifdef KIKI_KIT_UPDATES
    if (count == 4 && command[1] == "--check-kit")
        return command[2] == KIKI_LITE_VERSION && command[3] == kiki::lite::kit::target &&
               std::string(kiki::product::edition.channel) == "public" &&
               std::string(KIKI_ENGINE_NAME) == "kiki_runtime" ? 0 : 1;
#endif
    if (count == 2 && command[1] == "--release-identity") {
        std::printf("%s %s %s\n", KIKI_LITE_VERSION, kiki::product::edition.channel, KIKI_ENGINE_NAME);
        return 0;
    }
#ifdef KIKI_LINUX_UPDATES
    // Verify the staged portable executable, dynamic libraries and embedded
    // support without opening a window or touching any installed files.
    if (count==3 && command[1]=="--check-linux-bundle") {
        using namespace kiki::lite;
        Staging tmp;
        std::wstring why;
        Task task;
        return command[2]==std::to_string(linux_updates::installed()) && hasBundle() &&
               tmp.begin(fs::temp_directory_path(),why) &&
               unpackBundle(tmp.path()/"package",task,why) &&
               verifySupport(tmp.path()/"package/kiki",why) ? 0 : 1;
    }
#endif
    kiki::lite::errors::context("initializing UI");
    kiki::lite::ui::theme();
    constexpr auto test="--test-rom";
    if (count == 3 && command[1] == test) {
        kiki::lite::errors::context(kiki::lite::strings::testRom);
        return kiki::lite::ui::runPlayer(command[2]);
    }
    if (!kiki::lite::ui::confirmPrompt(kiki::lite::strings::startupWarning,
                                       kiki::lite::strings::openLite)) return 0;
    kiki::lite::errors::context("main window");
    kiki::lite::ui::Wizard window;
    kiki::lite::ui::showWindow(window);
    return Fl::run();
}

#endif

int main(int argc,char **argv) {
    using namespace kiki::lite;
    errors::install();
    try {
#ifdef _WIN32
        (void)argc;
        (void)argv;
        return run();
#else
        return run(argc,argv);
#endif
    } catch (...) {
        const auto log=errors::currentException("uncaught C++ exception");
        const auto *message=log==errors::Location::Portable ? strings::fatalPortable :
            log==errors::Location::Temporary ? strings::fatalTemporary : strings::fatalNoLog;
#ifdef _WIN32
        MessageBoxA(nullptr,message,strings::windowTitle,MB_OK|MB_ICONERROR);
#else
        fl_alert("%s",message);
#endif
        return 1;
    }
}

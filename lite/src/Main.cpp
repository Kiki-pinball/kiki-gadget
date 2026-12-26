#include "ErrorLog.h"
#include "Strings.h"
#include "Widgets.h"
#include <FL/Fl.H>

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


int main(int argc,char **argv) {
    using namespace kiki::lite;
    errors::install();
    try {
        return run(argc,argv);
    } catch (...) {
        const auto log=errors::currentException("uncaught C++ exception");
        const auto *message=log==errors::Location::Portable ? strings::fatalPortable :
            log==errors::Location::Temporary ? strings::fatalTemporary : strings::fatalNoLog;
        fl_alert("%s",message);
        return 1;
    }
}

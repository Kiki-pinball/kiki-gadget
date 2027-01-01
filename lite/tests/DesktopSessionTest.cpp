#include "DesktopSession.h"
#include <kiki/kiki_save_paths.h>
#include "RomPlayer.h"
#include "PlayerStartup.h"
#include "RomTools.h"
#include <fstream>
#include "Staging.h"
#include <chrono>
#include <iostream>
#include <thread>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace kiki::lite;
using namespace kiki::native;
using namespace std::chrono_literals;

static void check(bool ok, const std::string &why) {
    if (!ok) throw std::runtime_error(why);
}

int main(int argc, char **argv) try {
    DisplayMeter meter;
    meter.sample(1000,1,1,0);
    meter.painted = 7;
    meter.sample(1500,31,24,12);
    check(meter.rates.sourceFps == 60 && meter.rates.hostFps == 46 &&
          meter.rates.renderFps == 24 && meter.rates.drawFps == 14,"display rates");
    meter.sample(2000,0,0,0);
    check(!meter.rates.hostAvailable,"counter reset");
    std::wstring reason;
    DesktopSession runtime;
    LaunchSettings launch;
    std::atomic_bool cancelled{true};
    reason = L"previous error";
    check(!runtime.start(launch,reason,&cancelled) && !runtime.running() && reason.empty(),
          "cancel before startup");
    bool close = false, retired = false;
    int polls = 0;
    const bool played = ui::runPlayerStartup([&](const std::atomic_bool &stop) {
        const auto cutoff = std::chrono::steady_clock::now()+2s;
        while (!stop && std::chrono::steady_clock::now()<cutoff) std::this_thread::sleep_for(1ms);
        retired = stop.load();
        return true;  // Even a late successful load cannot resurrect a closed window.
    },[&] { return close; },[&](bool) { if (++polls==2) close = true; });
    check(!played && retired && polls>=2,"close while startup is pending");
    check(!ui::runPlayerStartup([](const auto &) { return false; },
          [] { return false; },[](bool) { std::this_thread::yield(); }),"startup failure");
    check(!runtime.start(launch,reason) && !runtime.running(),"missing runtime rejection");
    runtime.stop();
    for (unsigned i=0;i<4;++i) {
        auto html = ui::desktopToolDocument(i,"DEADPOOL_LE/1.16.0",false);
        check(html.find("window.acceptFrame") != std::string::npos &&
              html.find("<script src=") == std::string::npos &&
              html.find("<link rel=\"stylesheet\"") == std::string::npos,"tool document is incomplete");
        if (argc==2 && std::string(argv[1])=="--documents")
            std::ofstream("tool-"+std::to_string(i)+".html") << html;
    }
    const auto playfield = ui::desktopToolDocument(1,"SWORD_OF_RAGE_LE/1.19.0",false);
    check(playfield.find("\"playfield.png\"") != std::string::npos &&
          playfield.find("\"upper.png\"") != std::string::npos,
          "both surface layouts are available without a download");
    const auto future = ui::desktopToolDocument(1,"AEROSMITH_PRO/future",false);
    check(future.find("\"manual_drawing\"") != std::string::npos,
          "manual layout is available to a new profile");
    Table linked;
    linked.folder = fs::current_path();
    linked.rom = linked.folder/"offline";
    linked.binary = "games/deadpool_le/game";
    linked.platform = "spike2";
    linked.profile = "DEADPOOL_LE/1.16.0";
    linked.stateName = "deadpool_le-1.16.0";
    check(ui::prepareTest(linked,linked.folder,launch) &&
          launch.gamePath == io::name(linked.rom/linked.binary) &&
          launch.sysrootPath == io::name(linked.rom),"launch extraction without another inspection");
    linked.binary.clear();
    linked.rom += ".zip";
    check(ui::prepareTest(linked,linked.folder,launch) &&
          launch.gamePath == launch.sysrootPath && launch.gamePath == io::name(linked.rom),
          "launch saved ZIP without another inspection");
    check(fs::path(launch.runtimePath).filename() == runtimeLibrary, "wrong edition runtime");
    linked.rom = linked.folder / "dpool_116h_mix.zip";
    check(ui::prepareTest(linked,linked.folder,launch) && launch.gamePath == io::name(linked.rom) &&
          launch.statePath == io::name(kiki::saves::root() / linked.stateName),
          "modified ZIP uses the same game saves");
    linked.platform = "unknown-system";
    check(!ui::prepareTest(linked,linked.folder,launch),"unavailable platform accepted");
    if (argc == 1 || (argc==2 && std::string(argv[1])=="--documents")) return 0;
    check(argc == 4,"expected plugins folder, ROM path and profile");
    Staging work;
    check(work.begin(fs::current_path(),reason),"cannot create scratch directory");
    Table game;
    game.folder = work.path()/"table";
    game.rom = fs::canonical(argv[2]);
    game.profile = argv[3];
    check(ui::prepareTest(game,fs::canonical(argv[1]),launch),"invalid launch");
    const auto started = std::chrono::steady_clock::now();
    if (!runtime.start(launch,reason)) throw std::runtime_error(utf8(reason));
    // Check the directory directly without starting a second writer.
    const int saves = ::open(utf8(launch.statePath).c_str(), O_RDONLY | O_DIRECTORY);
    check(saves >= 0, "missing save directory");
    const bool unlocked = ::flock(saves, LOCK_EX | LOCK_NB) == 0;
    ::close(saves);
    check(unlocked, "Run ROM holds an exclusive save directory lock");
    const auto end = std::chrono::steady_clock::now()+150s;
    unsigned frames = 0;
    while (runtime.running() && std::chrono::steady_clock::now()<end) {
        runtime.serviceOutputChanges();
        if (runtime.pollPrimaryDisplay()) {
            ++frames;
            if (frames <= 20 || frames == 120) {
                const auto display = runtime.displaySnapshot();
                const auto &bytes = display->bgra;
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now()-started).count();
                std::cerr << "frame=" << frames << " ms=" << elapsed << " corner RGB="
                          << int(bytes.at(2)) << "," << int(bytes.at(1)) << "," << int(bytes.at(0)) << '\n';
            }
        }
        if (frames >= 120 && runtime.audioFrames() >= 48000) break;
        std::this_thread::sleep_for(8ms);
    }
    auto stats = runtime.videoStats();
    std::cerr << "frames=" << frames << " device=" << runtime.audioActive()
              << " PCM=" << runtime.audioFrames() << " HW=" << stats.hardware_decoded_frames
              << " SW=" << stats.software_decoded_frames << " fallback=" << stats.hardware_fallbacks << '\n';
    bool failed = false;
    auto why = runtime.stateText(&failed);
    check(runtime.running() && frames >= 2,utf8(why)+" no advancing display");
    check(runtime.audioActive() && runtime.audioFrames()>0,"no PCM played");
    kiki_machine_switch_info_t button{};
    button.struct_size = sizeof(button);
    check(runtime.api().machineProfileGetSwitch(game.profile.c_str(),0,&button) == KIKI_STATUS_OK &&
          button.manual_id_utf8,"no switches");
    kiki_switch_diagnostics_t diagnostics{};
    check(runtime.setSwitch(button.manual_id_utf8,true) &&
          runtime.switchState(button.manual_id_utf8,diagnostics) && diagnostics.desired_closed &&
          runtime.setSwitch(button.manual_id_utf8,false) &&
          runtime.switchState(button.manual_id_utf8,diagnostics) && !diagnostics.desired_closed,
          "switch press/release");
    runtime.stop();
    check(!runtime.running() && !runtime.audioActive(),"shutdown");
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}

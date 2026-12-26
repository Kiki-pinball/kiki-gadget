#pragma once
#include "Workflow.h"

namespace kiki::native { struct LaunchSettings; }
namespace kiki::lite {
inline constexpr auto runtimeLibrary = KIKI_ENGINE_FILE;
}
namespace kiki::lite::ui {
bool prepareTest(const Table &game, const fs::path &plugins, native::LaunchSettings &launch);
// The wizard keeps ownership of each child process handle until exit.
// Only the launched child receives a cooperative stop request.
class PlayerProcess {
public:
    PlayerProcess() = default;
    PlayerProcess(const PlayerProcess &) = delete;
    PlayerProcess &operator=(const PlayerProcess &) = delete;
    ~PlayerProcess();
    bool start(const Table &game);
    bool running();
    bool stop();
    enum class IcCommand { Activate, Login, Monitor };
    bool signalIc(IcCommand command);
    bool stopping() const { return stopping_; }
private:
    int pid_ = -1;
    bool stopping_ = false;
};
bool playerStopRequested();
int runPlayer(const fs::path &rom);
}

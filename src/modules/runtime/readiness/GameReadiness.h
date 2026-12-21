#pragma once
#include "../../vpx/table_script/TableIntegration.h"

namespace kiki::native::game_readiness {

struct State {
    bool rom = false;
    bool vpx = false;
    bool missingSidecar = false;

    bool ready() const { return rom || vpx; }
};

enum class RomPrimaryAction { SetUp, Run, Stop };

State fromAvailableLaunchPaths(bool romReady, bool tableSelected, bool sidecarExists = true);
State forIntegration(table_script::Integration integration, bool romReady,
                     bool tableSelected, bool sidecarExists, bool vpxDependenciesReady = true);
RomPrimaryAction romPrimaryAction(bool runtimeRunning, bool romReady);
bool editorBypassAvailable(bool editorLaunch, bool tableSelected, bool vpxReady);

}  // namespace kiki::native::game_readiness

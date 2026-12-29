#include "GameReadiness.h"

namespace kiki::native::game_readiness {

State forIntegration(table_script::Integration integration, bool romReady,
                     bool tableSelected, bool sidecarExists, bool vpxDependenciesReady) {
    if (integration == table_script::Integration::Vpx) return {false, tableSelected && vpxDependenciesReady, false};
    if (integration == table_script::Integration::Unknown) return {};
    return fromAvailableLaunchPaths(romReady, tableSelected, sidecarExists);
}

State fromAvailableLaunchPaths(bool romReady, bool tableSelected, bool sidecarExists) {
    return {romReady, tableSelected && sidecarExists, romReady && tableSelected && !sidecarExists};
}

RomPrimaryAction romPrimaryAction(bool runtimeRunning, bool romReady) {
    if (runtimeRunning) return RomPrimaryAction::Stop;
    return romReady ? RomPrimaryAction::Run : RomPrimaryAction::SetUp;
}

bool editorBypassAvailable(bool editorLaunch, bool tableSelected, bool vpxReady) {
    return editorLaunch && tableSelected && !vpxReady;
}

}  // namespace kiki::native::game_readiness

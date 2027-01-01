#include "StartupPresentation.h"

using namespace kiki::gadget_app;
namespace ui = kiki::gadget_app::startup_presentation;

constexpr bool checkLayout(int width, int height) {
    const auto welcome = ui::setupActions(width, height);
    const auto repair = ui::repair(width, 70, height, L"Missing runtime  -  C:\\VPX\nCheck files\nTry again");
    for (const auto row : {welcome, repair.actions}) {
        if (row.setupX < 0 || row.y < 70 || row.y + row.height > height) return false;
        if (row.settingsX + row.settingsWidth != width - row.setupX) return false;
        if (row.setupX + row.setupWidth + row.libraryWidth + 2*row.gap != row.settingsX) return false;
    }
    return repair.actions.y > repair.top + repair.height && repair.lines[1] == L"C:\\VPX";
}

static_assert(checkLayout(640, 480) && checkLayout(1280, 800));
static_assert(!canOpenLibrary(SetupReadiness::Checking, true));
static_assert(canOpenLibrary(SetupReadiness::Ready, false));
static_assert(!canOpenLibrary(setupReadiness(false, false, false), false));
static_assert(!canOpenLibrary(setupReadiness(false, true, false), false));
static_assert(canOpenLibrary(SetupReadiness::NeedsSetup, true));
static_assert(canOpenLibrary(SetupReadiness::NeedsRepair, true));

int main() {
    const auto here = std::filesystem::current_path();
    if (newSupportDestination(here)) return 1;
    if (newSupportDestination({}) || newSupportDestination("plugins/kiki")) return 2;
    if (!newSupportDestination(here / "missing-guided-setup-test-plugin")) return 3;
    return 0;
}

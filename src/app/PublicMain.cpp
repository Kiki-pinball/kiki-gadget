#include "GadgetEntry.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    return kiki::gadget_app::runApplication(instance, showCommand, nullptr);
}

#include "ExtractorCommands.h"
#include "CardCommandHelp.h"
#include <algorithm>

namespace kiki::gadget_app {

int runExtractorInspection(AppState *state, const CommandLine &command) {
    std::vector<std::wstring> arguments = command.extractArguments;
    if (arguments.size() == 1 &&
        (arguments[0] == L"--help" || arguments[0] == L"-h"))
        return showExtractorHelp(state, arguments);
    if (!arguments.empty() &&
        (arguments[0] == L"inspect-root" ||
         arguments[0] == L"inspect-library"))
        return runRootInspectionCommand(state, arguments);
    if (!arguments.empty() && arguments[0] == L"inspect-sysroot")
        return runSysrootInspectionCommand(state, arguments);
    if (!arguments.empty() && arguments[0] == L"plan-import")
        return runImportPlanCommand(state, arguments);
    if (!arguments.empty() && arguments[0] == L"relink")
        return runRelinkCommand(state, arguments);
    if (!arguments.empty() && arguments[0] == L"install-rom")
        return runRomPackageCommand(state, arguments);
    if (!arguments.empty() && arguments[0] == L"convert-rom")
        return runRomSetConversionCommand(state, arguments);

    // A playable archive contains the game itself. A card ZIP with explicit
    // member/cache options still uses the shared image-input selector below.
    if (arguments.size() >= 2 && arguments[1] == L"romset" &&
        std::find(arguments.begin(), arguments.end(), L"--image-member") == arguments.end() &&
        std::find(arguments.begin(), arguments.end(), L"--raw-cache") == arguments.end())
        return runRomSetInstallCommand(state, arguments);
    // Reject the retired install mode before expanding a potentially large archive.
    if (arguments.size() >= 2 && arguments[1] == L"extractall" &&
        std::find(arguments.begin() + 2, arguments.end(), L"--kiki") != arguments.end()) {
        writeConsole(L"To install a game, use kiki-gadget.exe --extract IMAGE romset ROM_FOLDER" KIKI_CARD_KEY_USAGE L"\r\n", true);
        return 2;
    }
    kiki::native::ImageInput imageInput;
    const int preparation = prepareExtractorInput(state, &arguments, &imageInput);
    if (preparation >= 0) return preparation;
    if (arguments.size() >= 2 && arguments[1] == L"imgbin")
        return runImageBinCommand(state, arguments);
    if (arguments.size() >= 2 &&
        (arguments[1] == L"ls" || arguments[1] == L"tree" ||
         arguments[1] == L"cat" || arguments[1] == L"dump"))
        return runImageFilesystemCommand(state, arguments);
    if (arguments.size() >= 2 &&
        (arguments[1] == L"sidx" || arguments[1] == L"verify"))
        return runImageVerificationCommand(state, arguments);
    if (arguments.size() >= 3 && arguments[1] == L"extractall")
        return runFullExtractionCommand(state, arguments);
    if (arguments.size() >= 3 && arguments[1] == L"romset")
        return runRomSetInstallCommand(state, arguments);
    return inspectImagePartitions(state, arguments);
}

}  // namespace kiki::gadget_app

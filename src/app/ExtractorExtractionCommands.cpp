#include "ExtractorCommands.h"
#include "../modules/game_import/images/CardSupport.h"
#include "CardCommandHelp.h"

#include "modules/game_import/extraction/RomSetInstallation.h"
#include "modules/game_import/extraction/RomSetConversion.h"

namespace kiki::gadget_app {

int runRomPackageCommand(AppState *state,
                         const std::vector<std::wstring> &arguments) {
    if (arguments.size() != 3) {
        writeConsole(
            L"Usage: kiki-gadget.exe --extract install-rom PACKAGE.kiki-rom ROM_FOLDER\r\n",
            true);
        return 2;
    }
    std::wstring error;
    bool native = false;
    if (!kiki::native::rom_bundle::inspectPackage(arguments[1], &error, &native)) {
        writeConsole(error + L"\r\n", true);
        return 4;
    }
    if (!native) {
        if (!kiki::native::card::hasReader) {
            writeConsole(L"This package needs a card format unavailable in this build.\r\n", true);
            return 4;
        }
        // The old command accepted a new directory. Also allow an existing
        // ROM folder, without ever replacing a ZIP in that folder.
        const bool created = CreateDirectoryW(arguments[2].c_str(), nullptr) != FALSE;
        const int status = runRomSetInstallCommand(state, {arguments[1], L"romset", arguments[2]});
        if (status && created) RemoveDirectoryW(arguments[2].c_str());
        return status;
    }
    kiki::native::rom_bundle::Result result;
    state->log.write(L"Installing Kiki ROM package " + arguments[1] +
                     L" to " + arguments[2]);
    if (!kiki::native::rom_bundle::extractPackage(
            arguments[1], arguments[2], &result, &error)) {
        state->log.write(L"Kiki ROM package installation failed: " + error);
        writeConsole(error + L"\r\n", true);
        return 4;
    }
    const std::wstring output =
        L"Installed and verified " + kiki::native::wide(result.manifest.gameId) +
        L" " + kiki::native::wide(result.manifest.version) + L" (" +
        std::to_wstring(result.manifest.files) + L" files, " +
        std::to_wstring(result.manifest.bytes) + L" bytes) to " +
        arguments[2] + L"\r\n";
    state->log.write(output);
    writeConsole(output);
    return 0;
}

int runFullExtractionCommand(AppState *state, const std::vector<std::wstring> &arguments) {
    std::wstring destination;
    std::wstring keyPath;
    bool valid = true;
    for (size_t index = 2; index < arguments.size(); ++index) {
        if (native::card::hasReader && arguments[index] == L"--key" && index + 1 < arguments.size()) {
            if (!keyPath.empty()) valid = false;
            keyPath = arguments[++index];
        } else if (arguments[index].rfind(L"--", 0) == 0 ||
                   !destination.empty()) {
            valid = false;
        } else {
            destination = arguments[index];
        }
    }
    if (!valid || destination.empty()) {
        writeConsole(L"Usage: kiki-gadget.exe --extract IMAGE extractall DESTINATION" KIKI_CARD_KEY_USAGE L"\r\n",
                     true);
        return 2;
    }
    std::wstring error;
    kiki::native::extract::AllResult result;
    state->log.write(L"Starting native all-partition extraction from " +
                     arguments[0] + L" to " + destination);
    if (!kiki::native::extract::extractAllRaw(
            arguments[0], destination, keyPath, &result, &error)) {
        state->log.write(L"Native all-partition extraction failed: " + error);
        writeConsole(error + L"\r\n", true);
        return 4;
    }
    const std::wstring output =
        L"Extracted " + std::to_wstring(result.partitions) +
        L" partition(s), " + std::to_wstring(result.files) + L" files (" +
        std::to_wstring(result.bytes) + L" bytes), skipped " +
        std::to_wstring(result.skipped) + L" partition(s) to " + destination +
        L"\r\n";
    state->log.write(output);
    writeConsole(output);
    return 0;
}

int runRomSetInstallCommand(AppState *state, const std::vector<std::wstring> &arguments) {
    const bool keyed = native::card::hasReader && arguments.size() == 5 && arguments[3] == L"--key" && !arguments[4].empty();
    if ((!keyed && arguments.size() != 3) || arguments[2].empty() || arguments[2] == L"--key") {
        writeConsole(L"Usage: kiki-gadget.exe --extract IMAGE romset ROM_FOLDER" KIKI_CARD_KEY_USAGE L"\r\n", true);
        return 2;
    }
    const std::wstring images = arguments[2];
    kiki::native::rom_set_install::Result result;
    std::wstring error;
    state->log.write(L"Installing " + arguments[0] + L" as a ROM set in " + images);
    kiki::native::rom_set_install::Result identity;
    const bool archive = kiki::native::rom_bundle::isPackagePath(arguments[0]) ||
        kiki::native::rom_set_install::archiveSource(arguments[0], &identity, nullptr);
    if (archive && keyed) {
        writeConsole(L"Only encrypted SD-card images accept --key.\r\n", true);
        return 2;
    }
    const bool ok = archive
        ? kiki::native::rom_set_install::installFromArchive(arguments[0], images, &result, &error)
        : kiki::native::rom_set_install::installFromImage(arguments[0], images, &result, &error,
                                                           {}, nullptr, nullptr, keyed ? arguments[4] : L"");
    if (!ok) {
        state->log.write(L"ROM set installation failed: " + error);
        writeConsole(error + L"\r\n", true);
        return 4;
    }
    const std::wstring output = L"Installed " + kiki::native::wide(result.gameId) + L" " +
        kiki::native::wide(result.version) + L" as " + result.setPath + (result.files ?
        L" (" + std::to_wstring(result.files) + L" files, " + std::to_wstring(result.links) + L" links, " +
        std::to_wstring(result.bytes) + L" bytes)" : L"") + L"\r\n";
    state->log.write(output);
    writeConsole(output);
    return 0;
}

int runRomSetConversionCommand(AppState *state, const std::vector<std::wstring> &arguments) {
    if (arguments.size() != 3) {
        writeConsole(L"Usage: kiki-gadget.exe --extract convert-rom OLD_ROOT MATCHING_IMAGE\r\n", true);
        return 2;
    }
    kiki::native::rom_set_install::Result result;
    std::wstring error;
    unsigned last = 101;
    const bool ok = kiki::native::rom_set_install::convertInstallation(arguments[1], arguments[2], &result, &error,
        [&](const kiki::native::extract::Progress &progress) {
            if (progress.percent != last) {
                last = progress.percent;
                writeConsole(std::to_wstring(last) + L"% " + progress.phase + L"\r\n");
            }
            return true;
        });
    const auto message = ok ? L"Verified ROM set: " + result.setPath + L"\r\nOriginal installation and saves retained; table selections unchanged.\r\n"
                            : error + L"\r\n";
    state->log.write(message);
    writeConsole(message, !ok);
    return ok ? 0 : 4;
}

int inspectImagePartitions(AppState *state, const std::vector<std::wstring> &arguments) {
    if (arguments.size() != 2 || arguments[1] != L"parts") {
        writeConsole(L"Usage:\r\n  kiki-gadget.exe --extract IMAGE parts\r\n"
                     L"  kiki-gadget.exe --extract IMAGE extractall DESTINATION" KIKI_CARD_KEY_USAGE L"\r\n",
                     true);
        return 2;
    }
    kiki::native::image::Inventory inventory;
    std::wstring error;
    if (!kiki::native::image::inspectRawImage(arguments[0], &inventory,
                                              &error)) {
        state->log.write(L"Image inspection failed: " + error);
        writeConsole(error + L"\r\n", true);
        return 4;
    }
    std::wstring output = L"Raw image: " + arguments[0] + L"\r\nSize: " +
        std::to_wstring(inventory.imageBytes) + L" bytes\r\nPlatform hint: " +
        (inventory.encrypted ? L"Encrypted SD card" :
                            L"Spike 1/2 (plaintext)") + L"\r\n";
    for (const kiki::native::image::Partition &partition :
         inventory.partitions) {
        wchar_t type[8]{};
        swprintf_s(type, L"0x%02x", partition.type);
        output += L"p" + std::to_wstring(partition.number) + L" type=" + type +
                  L" start=" + std::to_wstring(partition.firstLba) +
                  L" sectors=" + std::to_wstring(partition.sectorCount) +
                  L" " + kiki::native::image::fileSystemName(
                                 partition.fileSystem) +
                  L"\r\n";
    }
    state->log.write(L"Read-only image partition inventory completed: " +
                     arguments[0]);
    writeConsole(output);
    return 0;
}

}  // namespace kiki::gadget_app

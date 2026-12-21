#include "ExtractorCommands.h"
#include "../modules/game_import/images/CardSupport.h"
#include "CardCommandHelp.h"

namespace kiki::gadget_app {

int showExtractorHelp(AppState *state, const std::vector<std::wstring> &arguments) {
    (void)state;
    (void)arguments;
        writeConsole(
            L"Native extractor milestone:\r\n"
            L"  kiki-gadget.exe --extract IMAGE parts\r\n"
            L"  kiki-gadget.exe --extract IMAGE ls PARTITION [PATH]\r\n"
            L"  kiki-gadget.exe --extract IMAGE tree PARTITION [PATH]\r\n"
            L"  kiki-gadget.exe --extract IMAGE cat PARTITION PATH\r\n"
            L"  kiki-gadget.exe --extract IMAGE dump PARTITION [PATH] DESTINATION\r\n"
            L"  kiki-gadget.exe --extract IMAGE sidx [FILE]\r\n"
            L"  kiki-gadget.exe --extract IMAGE verify [COUNT]\r\n"
            L"  kiki-gadget.exe --extract IMAGE imgbin [FILE] [--strings]\r\n"
            L"  kiki-gadget.exe --extract install-rom PACKAGE.kiki-rom ROM_FOLDER\r\n"
            L"  kiki-gadget.exe --extract IMAGE extractall DESTINATION" KIKI_CARD_KEY_USAGE L"\r\n"
            L"  kiki-gadget.exe --extract IMAGE romset ROM_FOLDER" KIKI_CARD_KEY_USAGE L"\r\n"
            L"  kiki-gadget.exe --extract convert-rom OLD_ROOT MATCHING_IMAGE\r\n"
            L"  kiki-gadget.exe --extract inspect-root DIRECTORY [--full] [--json]\r\n"
            L"  kiki-gadget.exe --extract inspect-library DIRECTORY [--json]\r\n"
            L"  kiki-gadget.exe --extract inspect-sysroot DIRECTORY --platform PLATFORM --guest-abi ABI [--interpreter PATH] [--json]\r\n"
            L"  kiki-gadget.exe --extract relink ROOT --from OLD_ROOT\r\n"
            L"  kiki-gadget.exe --extract plan-import IMAGE DESTINATION [--raw-cache IMAGE.raw] [--image-member NAME]" KIKI_CARD_KEY_USAGE L" [--json]\r\n"
            L"Use romset to install a supported card image or a playable ZIP. Use extractall to inspect separate partitions.\r\n");
        return 0;
}

int runRootInspectionCommand(AppState *state, const std::vector<std::wstring> &arguments) {
        bool json = false;
        bool full = false;
        std::wstring path;
        bool valid = true;
        for (size_t index = 1; index < arguments.size(); ++index) {
            if (arguments[index] == L"--json") {
                if (json) valid = false;
                json = true;
            } else if (arguments[index] == L"--full" && arguments[0] == L"inspect-root") {
                if (full) valid = false;
                full = true;
            } else if (arguments[index].rfind(L"--", 0) == 0 ||
                       !path.empty()) {
                valid = false;
            } else {
                path = arguments[index];
            }
        }
        if (!valid || path.empty()) {
            writeConsole(L"Usage: kiki-gadget.exe --extract " + arguments[0] +
                             L" DIRECTORY [--full (inspect-root only)] [--json]\r\n", true);
            return 2;
        }
        if (arguments[0] == L"inspect-root") {
            const auto report = kiki::native::inspect::inspectRoot(path,
                full ? kiki::native::inspect::InspectionDepth::Full : kiki::native::inspect::InspectionDepth::Identity);
            writeConsole(json ? kiki::native::wide(
                                    kiki::native::inspect::rootJson(report)) + L"\r\n"
                              : kiki::native::inspect::rootText(report));
            state->log.write(L"Inspected extracted root " + report.path +
                             L": " + kiki::native::wide(report.layoutStatus));
            return report.layoutStatus == "complete" ? 0 : 2;
        }
        const auto report = kiki::native::inspect::inspectLibrary(path);
        writeConsole(json ? kiki::native::wide(
                                kiki::native::inspect::libraryJson(report)) + L"\r\n"
                          : kiki::native::inspect::libraryText(report));
        state->log.write(L"Inspected extracted-root library " + report.path +
                         L": " + std::to_wstring(report.roots.size()) + L" root(s)");
        return report.error.empty() ? 0 : 2;
}

int runSysrootInspectionCommand(AppState *state, const std::vector<std::wstring> &arguments) {
        bool json = false;
        bool valid = true;
        std::wstring path;
        std::string platform;
        std::string guestAbi;
        std::string interpreter;
        for (size_t index = 1; index < arguments.size(); ++index) {
            const std::wstring &value = arguments[index];
            auto option = [&](const wchar_t *name, std::string *destination) {
                if (value != name || index + 1 >= arguments.size() ||
                    !destination->empty()) return false;
                *destination = kiki::native::utf8(arguments[++index]);
                return true;
            };
            if (value == L"--json") {
                if (json) valid = false;
                json = true;
            } else if (option(L"--platform", &platform) ||
                       option(L"--guest-abi", &guestAbi) ||
                       option(L"--interpreter", &interpreter)) {
                continue;
            } else if (value.rfind(L"--", 0) == 0 || !path.empty()) {
                valid = false;
            } else {
                path = value;
            }
        }
        if (!valid || path.empty() || platform.empty() || guestAbi.empty()) {
            writeConsole(L"Usage: kiki-gadget.exe --extract inspect-sysroot DIRECTORY --platform PLATFORM --guest-abi ABI [--interpreter PATH] [--json]\r\n",
                         true);
            return 2;
        }
        const auto report = kiki::native::inspect::inspectSysroot(
            path, platform, guestAbi, interpreter);
        writeConsole(json ? kiki::native::wide(
                                kiki::native::inspect::sysrootJson(report)) + L"\r\n"
                          : kiki::native::inspect::sysrootText(report));
        state->log.write(L"Inspected sysroot " + report.path +
                         (report.structurallyCompatible ? L": compatible"
                                                        : L": findings"));
        return report.structurallyCompatible ? 0 : 2;
}

int runImportPlanCommand(AppState *state, const std::vector<std::wstring> &arguments) {
        bool json = false;
        bool valid = true;
        std::vector<std::wstring> positional;
        std::wstring rawCache;
        std::wstring keyPath;
        std::string imageMember;
        for (size_t index = 1; index < arguments.size(); ++index) {
            const std::wstring &value = arguments[index];
            auto wideOption = [&](const wchar_t *name,
                                  std::wstring *destination) {
                if (value != name || index + 1 >= arguments.size() ||
                    !destination->empty()) return false;
                *destination = arguments[++index];
                return true;
            };
            if (value == L"--json") {
                if (json) valid = false;
                json = true;
            } else if (wideOption(L"--raw-cache", &rawCache) ||
                       (native::card::hasReader && wideOption(L"--key", &keyPath))) {
                continue;
            } else if (value == L"--image-member" &&
                       index + 1 < arguments.size() && imageMember.empty()) {
                imageMember = kiki::native::utf8(arguments[++index]);
            } else if (value.rfind(L"--", 0) == 0) {
                valid = false;
            } else {
                positional.push_back(value);
            }
        }
        if (!valid || positional.size() != 2) {
            writeConsole(L"Usage: kiki-gadget.exe --extract plan-import IMAGE DESTINATION [--raw-cache IMAGE.raw] [--image-member NAME]" KIKI_CARD_KEY_USAGE L" [--json]\r\n",
                         true);
            return 2;
        }
        const auto report = kiki::native::importplan::plan(
            positional[0], positional[1], rawCache, imageMember, keyPath);
        writeConsole(json ? kiki::native::wide(
                                kiki::native::importplan::toJson(report)) + L"\r\n"
                          : kiki::native::importplan::toText(report));
        state->log.write(L"Planned native import from " + report.resolvedSource +
                         L": " + kiki::native::wide(report.status));
        return report.ready ? 0 : 2;
}

int runRelinkCommand(AppState *state, const std::vector<std::wstring> &arguments) {
    (void)state;
        if (arguments.size() != 4 || arguments[2] != L"--from") {
            writeConsole(L"Usage: kiki-gadget.exe --extract relink ROOT --from OLD_ROOT\r\n",
                         true);
            return 2;
        }
        std::uint64_t count = 0;
        std::wstring error;
        if (!kiki::native::relink::repair(arguments[1], arguments[3],
                                          arguments[1], &count, &error)) {
            writeConsole(error + L"\r\n", true);
            return 4;
        }
        writeConsole(L"relinked " + std::to_wstring(count) +
                     L" junction(s) under " + arguments[1] + L"\r\n");
        return 0;
}

}  // namespace kiki::gadget_app

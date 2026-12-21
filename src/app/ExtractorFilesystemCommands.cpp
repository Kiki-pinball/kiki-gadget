#include "ExtractorCommands.h"

namespace kiki::gadget_app {

int runImageFilesystemCommand(AppState *state, const std::vector<std::wstring> &arguments) {
        const std::wstring &verb = arguments[1];
        const bool validCount =
            ((verb == L"ls" || verb == L"tree") &&
             (arguments.size() == 3 || arguments.size() == 4)) ||
            (verb == L"cat" && arguments.size() == 4) ||
            (verb == L"dump" &&
             (arguments.size() == 4 || arguments.size() == 5));
        wchar_t *end = nullptr;
        const unsigned long number = arguments.size() > 2
            ? wcstoul(arguments[2].c_str(), &end, 10) : 0;
        if (!validCount || !number || number > 255 || !end || *end) {
            writeConsole(L"Usage:\r\n"
                         L"  kiki-gadget.exe --extract IMAGE ls PARTITION [PATH]\r\n"
                         L"  kiki-gadget.exe --extract IMAGE tree PARTITION [PATH]\r\n"
                         L"  kiki-gadget.exe --extract IMAGE cat PARTITION PATH\r\n"
                         L"  kiki-gadget.exe --extract IMAGE dump PARTITION [PATH] DESTINATION\r\n",
                         true);
            return 2;
        }
        std::wstring error;
        const std::string guestPath =
            (verb == L"dump" && arguments.size() == 4) ||
            ((verb == L"ls" || verb == L"tree") && arguments.size() == 3)
                ? "/" : kiki::native::utf8(arguments[3]);
        if (verb == L"ls" || verb == L"tree") {
            std::wstring output;
            if (!kiki::native::imagetools::list(
                    arguments[0], static_cast<unsigned>(number), guestPath,
                    verb == L"tree", &output, &error)) {
                writeConsole(error + L"\r\n", true);
                return 4;
            }
            writeConsole(output);
            return 0;
        }
        if (verb == L"cat") {
            std::uint64_t bytes = 0;
            if (!kiki::native::imagetools::cat(
                    arguments[0], static_cast<unsigned>(number), guestPath,
                    GetStdHandle(STD_OUTPUT_HANDLE), &bytes, &error)) {
                writeConsole(error + L"\r\n", true);
                return 4;
            }
            state->log.write(L"Streamed " + std::to_wstring(bytes) +
                             L" image bytes to stdout.");
            return 0;
        }
        const std::wstring destination = arguments.back();
        std::uint64_t files = 0;
        std::uint64_t bytes = 0;
        if (!kiki::native::imagetools::dump(
                arguments[0], static_cast<unsigned>(number), guestPath,
                destination, &files, &bytes, &error)) {
            writeConsole(error + L"\r\n", true);
            return 4;
        }
        writeConsole(L"extracted " + std::to_wstring(files) + L" files, " +
                     std::to_wstring(bytes) + L" bytes -> " + destination +
                     L"\r\n");
        return 0;
}

int runImageVerificationCommand(AppState *state, const std::vector<std::wstring> &arguments) {
    (void)state;
        std::uint64_t limit = 0;
        bool valid = arguments.size() <= 3;
        if (valid && arguments[1] == L"verify" && arguments.size() == 3) {
            wchar_t *end = nullptr;
            limit = _wcstoui64(arguments[2].c_str(), &end, 10);
            valid = limit && end && !*end;
        }
        if (!valid) {
            writeConsole(L"Usage:\r\n"
                         L"  kiki-gadget.exe --extract IMAGE sidx [FILE]\r\n"
                         L"  kiki-gadget.exe --extract IMAGE verify [COUNT]\r\n",
                         true);
            return 2;
        }
        std::wstring output;
        std::wstring error;
        std::uint64_t bad = 0;
        const bool ok = arguments[1] == L"sidx"
            ? (arguments.size() == 3
                   ? kiki::native::imagetools::sidxFile(arguments[2], &output,
                                                        &error)
                   : kiki::native::imagetools::sidx(arguments[0], &output,
                                                    &error))
            : kiki::native::imagetools::verify(arguments[0], limit, &output,
                                                &bad, &error);
        if (!ok) {
            writeConsole(error + L"\r\n", true);
            return 4;
        }
        writeConsole(output);
        return 0;
}

}  // namespace kiki::gadget_app

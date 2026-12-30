#include "ExtractorCommands.h"

namespace kiki::gadget_app {

int prepareExtractorInput(AppState *state,
                          std::vector<std::wstring> *argumentsPointer,
                          kiki::native::ImageInput *imageInput) {
    auto &arguments = *argumentsPointer;
        std::wstring rawCache;
        std::string imageMember;
        std::vector<std::wstring> filtered;
        filtered.reserve(arguments.size());
        filtered.push_back(arguments[0]);
        bool validInputOptions = true;
        for (size_t index = 1; index < arguments.size(); ++index) {
            if (arguments[index] == L"--raw-cache" &&
                index + 1 < arguments.size() && rawCache.empty()) {
                rawCache = arguments[++index];
            } else if (arguments[index] == L"--image-member" &&
                       index + 1 < arguments.size() && imageMember.empty()) {
                imageMember = kiki::native::utf8(arguments[++index]);
            } else if (arguments[index] == L"--raw-cache" ||
                       arguments[index] == L"--image-member") {
                validInputOptions = false;
            } else filtered.push_back(arguments[index]);
        }
        if (!validInputOptions) {
            writeConsole(L"--raw-cache and --image-member require one value and may be passed only once.\r\n",
                         true);
            return 2;
        }
        fs::path temporaryDirectory = state->paths.cacheDirectory;
        if (filtered.size() >= 3 && filtered[1] == L"extractall")
            temporaryDirectory = fs::path(native::absoluteWindowsPath(filtered[2])).parent_path();
        if (filtered.size() >= 3 && filtered[1] == L"romset")
            temporaryDirectory = native::absoluteWindowsPath(filtered[2]);
        std::wstring error;
        if (!imageInput->open(filtered[0], rawCache, imageMember,
                             temporaryDirectory.wstring(), &error)) {
            writeConsole(error + L"\r\n", true);
            return 4;
        }
        filtered[0] = imageInput->path();
        arguments = std::move(filtered);
        if (imageInput->reusedCache())
            state->log.write(L"Reused raw cache " + imageInput->path() +
                             L" from matching ZIP metadata.");
    return -1;
}

int runImageBinCommand(AppState *state, const std::vector<std::wstring> &arguments) {
    (void)state;
        bool strings = false;
        bool valid = true;
        std::wstring standalone;
        for (size_t index = 2; index < arguments.size(); ++index) {
            if (arguments[index] == L"--strings") {
                if (strings) valid = false;
                strings = true;
            } else if (arguments[index].rfind(L"--", 0) == 0 ||
                       !standalone.empty()) {
                valid = false;
            } else standalone = arguments[index];
        }
        if (!valid) {
            writeConsole(L"Usage: kiki-gadget.exe --extract IMAGE imgbin [FILE] [--strings]\r\n",
                         true);
            return 2;
        }
        std::wstring output, error;
        if (!kiki::native::formats::imageBin(arguments[0], standalone, strings,
                                             &output, &error)) {
            writeConsole(error + L"\r\n", true);
            return 4;
        }
        writeConsole(output);
        return 0;
}

}  // namespace kiki::gadget_app

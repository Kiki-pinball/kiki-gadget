#include "TopperVideoConversion.h"
#include "TopperInstall.h"
#include "TopperSource.h"
#include "BackglassWindowDetail.h"
#include "platform/windows/VideoConversion.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/dialogs/ChoiceDialog.h"
#include "platform/windows/dialogs/Notice.h"
#include <filesystem>

namespace kiki::native::backglass {
bool offerTopperConversion(State &state, const std::wstring &source, bool deleteSource,
                           const media_installation::Source &origin, const std::wstring &reason) {
    const auto choice = choice::show(state.window, L"Topper video format", L"Make a compatible copy?",
        reason + L"\r\n\r\nGadget can ask Windows to convert a copy to H.264 MP4. "
        L"The original file stays unchanged. The installed copy will be silent, because the topper player does not play audio.",
        {{1, L"Convert and install", L"Use Windows' built-in converter. No extra software download is needed."}},
        1, tool_theme::dialogForPalette(state.context.launchpadPalette));
    if (choice != 1) {
        if (deleteSource) DeleteFileW(source.c_str());
        state.setMessage(L"Kept the existing topper. No video was installed.");
        return false;
    }
    const auto root = centralDataRoot();
    GUID id{}; wchar_t name[40]{};
    if (root.empty() || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40)) {
        if (deleteSource) DeleteFileW(source.c_str());
        state.setMessage(L"Gadget could not create a location for the converted video.");
        return false;
    }
    const auto folder = std::filesystem::path(root) / L"cache" / L"video-conversion";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) {
        if (deleteSource) DeleteFileW(source.c_str());
        state.setMessage(L"Gadget could not create a location for the converted video.");
        return false;
    }
    const auto output = (folder / (std::wstring(name) + L".mp4")).wstring();
    const auto target = state.window;
    state.downloading = true;
    state.convertingVideo = true;
    state.refreshActions();
    state.downloadCancel = state.workers.run([target, source, deleteSource, origin, output](const CancelToken &cancel) {
        auto result = std::make_unique<ConvertedTopper>();
        result->path = output;
        result->source = origin;
        unsigned last = 101;
        result->ok = video_conversion::convert(source, output, [target, cancel, &last](unsigned percent) {
            if (cancel->load()) return false;
            if (percent != last) {
                last = percent;
                postResult(target, kDownloadProgress, percent, std::make_unique<std::wstring>(
                    std::to_wstring(percent) + L"% — preparing a compatible copy"));
            }
            return true;
        }, &result->error);
        if (result->ok) result->ok = validateTopperMp4(output, &result->error);
        if (deleteSource) DeleteFileW(source.c_str());
        postResult(target, kTopperConversionFinished, 0, std::move(result));
    });
    const auto cancel = state.downloadCancel;
    state.progress.show(state.instance, state.window, conversionTitle, state.context.launchpadPalette,
        [&state, cancel] { cancel->store(true); state.progress.disableCancel(); });
    state.progress.setIndeterminate(true);
    state.progress.setStatus(conversionTitle, L"Opening the video with Windows...");
    return true;
}

void topperConversionFinished(State &state, std::unique_ptr<ConvertedTopper> result) {
    const bool cancelled = state.downloadCancel && state.downloadCancel->load();
    state.downloading = false;
    state.convertingVideo = false;
    state.downloadCancel.reset();
    state.progress.close();
    state.workers.reap();
    state.refreshActions();
    if (cancelled) {
        state.setMessage(L"Conversion cancelled. Your original video and installed topper were kept.");
        return;
    }
    if (!result) return;
    if (!result->ok) {
        state.setMessage(result->error);
        notice::show(state.window, result->error.c_str(), L"Video conversion failed", MB_OK | MB_ICONWARNING);
        return;
    }
    InstallationGuard guard(state);
    installPreparedTopper(state, result->path, false, result->source);
}
} // namespace kiki::native::backglass

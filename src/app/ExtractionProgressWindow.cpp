#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {
namespace {

// The worker observes cancellation at a safe boundary.
void cancelExtractionSafely(AppState *state) {
    if (!state) return;
    state->extractionCancel.store(true);
    state->extractionProgress.setStatus(
        L"Cancelling safely...",
        L"Stopping at a safe point...");
    state->extractionProgress.disableCancel();
}

}  // namespace

// Native package adapters can report unpacking through the same window.
void showExtractionProgress(AppState *state, bool installsRomSet) {
    if (!state || state->extractionProgress.visible()) return;
    if (!state->extractionProgress.show(
            GetModuleHandleW(nullptr), state->window,
            installsRomSet ? L"Installing game files" : L"Extracting game files",
            state->workbench.launchpadPalette,
            [state] { cancelExtractionSafely(state); }))
        return;
    state->extractionProgress.setStatus(
        installsRomSet ? L"Preparing installation" : L"Preparing extraction",
        L"Reading the selected image...");
}

void updateExtractionProgress(AppState *state,
                              const kiki::native::extract::Progress &progress) {
    if (!state || !state->extractionProgress.visible()) return;
    const std::wstring current = progress.currentFile.empty()
        ? L"Finalizing..." : L"Current file: " + progress.currentFile;
    state->extractionProgress.setStatus(progress.phase, current);
    state->extractionProgress.setPercent(progress.percent);
}

void closeExtractionProgress(AppState *state) {
    if (!state) return;
    state->extractionProgress.close();
}

}  // namespace kiki::gadget_app

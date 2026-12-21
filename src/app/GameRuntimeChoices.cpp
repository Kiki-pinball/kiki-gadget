#include "GameRuntimeChoices.h"

namespace kiki::gadget_app {

const wchar_t *gameRuntimeOptionLabel(
    kiki::native::workbench::RuntimeToggle option) {
    using Toggle = kiki::native::workbench::RuntimeToggle;
    switch (option) {
        case Toggle::InsiderConnected:
            return L"Local Insider Connected";
        case Toggle::Topper:
            return L"Tell the game a topper is installed";
        case Toggle::FactoryConfigInvalid:
            return L"Factory configuration";
        case Toggle::QrReaderDisconnected:
            return L"QR reader";
        case Toggle::Spike2Serialized:
            return L"Serialized scheduling (Spike 2 diagnostic)";
        case Toggle::Spike2DirectVideo:
            return L"Video playback (Spike 2)";
    }
    return L"Runtime option";
}

int runtimeChoiceSelection(int overrideValue) {
    return overrideValue < 0 ? 0 : overrideValue ? 1 : 2;
}

int runtimeOverrideFromChoice(std::intptr_t selection) {
    return selection == 1 ? 1 : selection == 2 ? 0 : -1;
}

std::array<std::wstring, 3> gameRuntimeChoices(
    const kiki::native::workbench::Settings &settings,
    kiki::native::workbench::RuntimeToggle option) {
    using Toggle = kiki::native::workbench::RuntimeToggle;
    const bool global = kiki::native::workbench::globalRuntimeToggle(
        settings, option);
    switch (option) {
        case Toggle::InsiderConnected:
            return {std::wstring(L"Use global setting (currently ") +
                        (global ? L"On)" : L"Off)"),
                    L"Enable for this game", L"Disable for this game"};
        case Toggle::Topper:
            return {std::wstring(L"Use global setting (currently ") +
                        (global ? L"Available)" : L"Unavailable)"),
                    L"Show topper as installed for this game",
                    L"Show no topper for this game"};
        case Toggle::FactoryConfigInvalid:
            return {std::wstring(L"Use default (currently ") +
                        (global ? L"Problem)" : L"Normal)"),
                    L"Simulate problem for this game",
                    L"Report normal for this game"};
        case Toggle::QrReaderDisconnected:
            return {std::wstring(L"Use default (currently ") +
                        (global ? L"Disconnected)" : L"Connected)"),
                    L"Simulate disconnect for this game",
                    L"Report connected for this game"};
        case Toggle::Spike2DirectVideo:
            return {L"Use Runtime options setting (default: Direct)", L"Direct video (FFmpeg)",
                    L"GStreamer video"};
        case Toggle::Spike2Serialized:
            return {L"Use Runtime options setting", L"Serialize for this game",
                    L"Run concurrently for this game"};
    }
    return {L"Use default", L"On for this game", L"Off for this game"};
}

bool effectiveGameRuntimeChoice(
    const kiki::native::workbench::Settings &settings,
    const kiki::native::workbench::RuntimeOverrides &overrides,
    kiki::native::workbench::RuntimeToggle option) {
    const int overrideValue =
        kiki::native::workbench::runtimeOverride(overrides, option);
    return overrideValue >= 0
        ? overrideValue != 0
        : kiki::native::workbench::globalRuntimeToggle(settings, option);
}

std::array<std::wstring, 4> topperSourceChoices(bool hasVideo,
                                                bool hasKikiTopper) {
    return {L"Automatic (installed download, else the Kiki topper)",
            hasVideo ? L"Installed download"
                     : L"Installed download (none installed)",
            hasKikiTopper ? L"This game's Kiki topper"
                          : L"This game's Kiki topper (none for this game)",
            L"No topper"};
}

int topperSourceSelection(std::wstring_view source) {
    /* "led" is the retired spelling of the Kiki-topper choice, from before
     * screen-composited toppers joined the LED ones. */
    return source == L"video" || source == L"image" ? 1
        : source == L"kiki" || source == L"led" ? 2
        : source == L"off" ? 3 : 0;
}

std::wstring topperSourceFromChoice(std::intptr_t selection) {
    switch (selection) {
        case 1: return L"video";
        case 2: return L"kiki";
        case 3: return L"off";
        default: return {};
    }
}

std::wstring gameRuntimeSummaryText(
    const kiki::native::workbench::Settings &settings,
    const kiki::native::workbench::RuntimeOverrides &choices) {
    using Toggle = kiki::native::workbench::RuntimeToggle;
    const auto enabled = [&](Toggle option) {
        return effectiveGameRuntimeChoice(settings, choices, option);
    };
    std::wstring summary = L"Local Insider Connected: ";
    summary += enabled(Toggle::InsiderConnected) ? L"On" : L"Off";
    summary += L"    \u2022    Topper available: ";
    summary += enabled(Toggle::Topper) ? L"Yes" : L"No";
    summary += L"\r\nFactory configuration: ";
    summary += enabled(Toggle::FactoryConfigInvalid) ? L"Problem" : L"Normal";
    summary += L"    \u2022    QR reader: ";
    summary += enabled(Toggle::QrReaderDisconnected)
        ? L"Disconnected" : L"Connected";
    return summary;
}

}  // namespace kiki::gadget_app

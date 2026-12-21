#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void paintRemoteSummary(Context *context, HDC device, const RECT &client,
                        const remote::Snapshot &remoteState) {
    const ToolTheme theme = toolTheme(context);
    RECT title{scaled(context->window, 22), scaled(context->window, 24),
               client.right - scaled(context->window, 148),
               scaled(context->window, 62)};
    SetTextColor(device, theme.muted);
    RECT detail{title.left, toolHeaderHeight(context->window) +
                                scaled(context->window, 24), title.right,
                client.bottom - scaled(context->window, 20)};
    std::wstring text;
    if (remoteState.connected) {
        text = remoteState.status + L"\r\n\r\n";
        const auto appendStates = [&](const wchar_t *heading,
                                      const std::vector<remote::DeviceState> &states,
                                      size_t maximum) {
            text += heading + std::wstring(L"  ") +
                    std::to_wstring(states.size()) + L"\r\n";
            for (size_t index = 0; index < std::min(maximum, states.size()); ++index) {
                const auto &state = states[index];
                text += L"  " + (!state.name.empty() ? state.name : state.key) +
                        L"  " + (state.active ? L"ON" : L"off");
                if (state.value != 0.0)
                    text += L"  " +
                            std::to_wstring(static_cast<int>(state.value));
                text += L"\r\n";
            }
        };
        if (context->kind == Kind::Lights)
            appendStates(L"LAMPS", remoteState.lamps, 18);
        else if (context->kind == Kind::Devices) {
            appendStates(L"DRIVERS", remoteState.drivers, 10);
            appendStates(L"SERVOS", remoteState.servos, 10);
            appendStates(L"SWITCHES", remoteState.switches, 10);
        } else {
            appendStates(L"LIVE DRIVER VALUES", remoteState.drivers, 12);
            appendStates(L"LIVE SERVO VALUES", remoteState.servos, 12);
            text += L"\r\nA scrolling time-series renderer is the next charting layer; current values are live from VPX.";
        }
    } else {
        text = context->kind == Kind::Lights
            ? L"Attach to the running table from the Launchpad to receive live lamp state. Playfield artwork selection is still pending."
            : context->kind == Kind::Devices
            ? L"Attach to the running table from the Launchpad to list its Driver, Switch, Light, and Motor Reference rows; lamps."
            : L"Attach to the running table from the Launchpad to chart live motor, driver, and servo values.";
    }
    DrawTextW(device, text.c_str(), -1, &detail, DT_LEFT | DT_WORDBREAK);
}

}  // namespace kiki::native::workspace

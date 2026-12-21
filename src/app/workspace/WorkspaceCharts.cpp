#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

bool motorish(const remote::DeviceState &state) {
    std::wstring kind = state.kind;
    std::transform(kind.begin(), kind.end(), kind.begin(),
                   [](wchar_t value) { return std::towupper(value); });
    std::wstring name = state.name;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](wchar_t value) { return std::towupper(value); });
    return kind.find(L"MOTOR") != std::wstring::npos ||
           kind == L"SERVO" || name.find(L"MOTOR") != std::wstring::npos;
}

std::wstring upper(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towupper(character); });
    return value;
}

bool motorDrive(const remote::DeviceState &state) {
    return upper(state.kind) == L"MOTOR_DRIVE";
}

std::vector<remote::DeviceState> liveMechanisms(
    Context *context, const remote::Snapshot &attached) {
    const remote::Snapshot snapshot = liveDeviceSnapshot(context, attached);
    std::vector<remote::DeviceState> rows = snapshot.drivers;
    rows.insert(rows.end(), snapshot.servos.begin(), snapshot.servos.end());
    std::stable_sort(rows.begin(), rows.end(),
        [](const auto &left, const auto &right) {
            return markerKey(left) < markerKey(right);
        });
    return rows;
}

std::map<std::wstring, playfield::Point> *mechanismPositions(
    Context *context, const remote::DeviceState &state) {
    const std::wstring kind = upper(state.kind);
    if (kind.find(L"SERVO") != std::wstring::npos)
        return &context->playfieldLayout.servos;
    if (kind.find(L"MOTOR") != std::wstring::npos || motorish(state))
        return &context->playfieldLayout.motors;
    return &context->playfieldLayout.drivers;
}

void refreshChartControlState(Context *context) {
    if (!context || context->kind != Kind::Charts) return;
    const int selected = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdChartDevice), CB_GETCURSEL, 0, 0));
    const bool enabled = selected >= 0 &&
        static_cast<size_t>(selected) < context->chartDevices.size() &&
        motorDrive(context->chartDevices[static_cast<size_t>(selected)]);
    for (int id : {IdChartThreshold, IdChartDwellOn, IdChartDwellOff,
                   IdChartWindow})
        setEnabledIfChanged(GetDlgItem(context->window, id), enabled);
}

void updateCharts(Context *context, const remote::Snapshot &snapshot) {
    if (!context || context->kind != Kind::Charts) return;
    std::vector<remote::DeviceState> devices;
    for (const auto *family : {&snapshot.lamps, &snapshot.drivers,
                               &snapshot.servos})
        for (const auto &state : *family)
            if (motorish(state)) devices.push_back(state);
    std::stable_sort(devices.begin(), devices.end(),
        [](const auto &left, const auto &right) {
            return markerKey(left) < markerKey(right);
        });
    HWND selector = GetDlgItem(context->window, IdChartDevice);
    bool identityChanged = devices.size() != context->chartDevices.size();
    if (!identityChanged)
        for (size_t index = 0; index < devices.size(); ++index)
            if (devices[index].key != context->chartDevices[index].key)
                identityChanged = true;
    if (identityChanged && selector) {
        const int previous = static_cast<int>(SendMessageW(
            selector, CB_GETCURSEL, 0, 0));
        std::wstring previousKey;
        if (previous >= 0 &&
            static_cast<size_t>(previous) < context->chartDevices.size())
            previousKey = context->chartDevices[static_cast<size_t>(previous)].key;
        SendMessageW(selector, CB_RESETCONTENT, 0, 0);
        int selected = 0;
        for (size_t index = 0; index < devices.size(); ++index) {
            std::wstring label =
                (!devices[index].kind.empty() ? devices[index].kind + L" " : L"") +
                (!devices[index].manualId.empty() ? devices[index].manualId :
                                                    devices[index].key) +
                L"  " + devices[index].name;
            SendMessageW(selector, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
            if (devices[index].key == previousKey) selected = static_cast<int>(index);
        }
        if (!devices.empty()) SendMessageW(selector, CB_SETCURSEL, selected, 0);
    }
    context->chartDevices = std::move(devices);
    refreshChartControlState(context);
    const ULONGLONG now = GetTickCount64();
    for (const auto &device : context->chartDevices) {
        auto &history = context->chartHistory[device.key];
        if (history.empty() || history.back().value != device.value ||
            now - history.back().time >= 200)
            history.push_back({now, device.value});
        const ULONGLONG window = static_cast<ULONGLONG>(
            context->chartWindowSeconds) * 1000;
        const ULONGLONG cutoff = now > window ? now - window : 0;
        while (history.size() > 2 && history[1].time < cutoff)
            history.erase(history.begin());
    }
}

}  // namespace kiki::native::workspace

#pragma once

#include "../remote/RemoteSession.h"
#include "../../host/RuntimeHostTypes.h"

namespace kiki::native::advanced_session {

inline remote::Snapshot deviceSnapshotFromLocal(const RuntimeDeviceSnapshot &local) {
    remote::Snapshot result;
    const auto convert = [](const auto &source, const wchar_t *family) {
        std::vector<remote::DeviceState> rows;
        for (const auto &item : source) {
            remote::DeviceState row;
            row.manualId = item.manualId;
            row.key = std::wstring(family) + L":" + (!item.manualId.empty()
                ? item.manualId : item.address.empty()
                    ? std::to_wstring(item.slot) + L":" + std::to_wstring(item.index)
                    : item.address);
            row.address = item.address;
            row.name = item.name;
            row.kind = item.kind;
            row.slot = item.slot;
            row.index = item.index;
            row.value = item.value;
            row.active = item.active;
            row.native = item.native;
            row.stateKnown = item.stateKnown;
            rows.push_back(std::move(row));
        }
        return rows;
    };
    result.connected = true;
    result.status = L"Local ROM session";
    result.switches = convert(local.switches, L"switch");
    result.drivers = convert(local.drivers, L"driver");
    result.servos = convert(local.servos, L"servo");
    result.lamps = convert(local.lamps, L"lamp");
    result.deviceHealthKnown = true;
    result.droppedDeviceEvents = local.droppedEvents;
    return result;
}

}  // namespace kiki::native::advanced_session

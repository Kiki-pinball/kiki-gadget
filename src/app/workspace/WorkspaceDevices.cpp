#include "WorkspaceWindowOperations.h"

#include "modules/workspace/presentation/ManualReference.h"

#include <algorithm>
#include <cwctype>
#include <iterator>
#include <limits>
#include <string_view>

namespace kiki::native::workspace {

std::wstring markerKey(const remote::DeviceState &state) {
    std::wstring result = !state.manualId.empty() ? state.manualId : state.key;
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t value) { return std::towupper(value); });
    return result;
}

std::vector<remote::DeviceState> liveLamps(Context *context) {
    const remote::Snapshot remoteState = context->owner->remoteSession
        ? context->owner->remoteSession->snapshot() : remote::Snapshot{};
    if (remoteState.connected) return remoteState.lamps;
    std::vector<remote::DeviceState> result;
    if (!context->owner->runtime || !context->owner->runtime->running())
        return result;
    std::vector<RuntimeLampState> local;
    if (!context->owner->runtime->lampStates(&local, nullptr)) return result;
    result.reserve(local.size());
    for (const auto &lamp : local) {
        remote::DeviceState state;
        state.key = lamp.manualId;
        state.manualId = lamp.manualId;
        state.name = lamp.name;
        state.kind = lamp.kind;
        state.value = lamp.value;
        state.active = lamp.active;
        result.push_back(std::move(state));
    }
    return result;
}

expression::Frame expressionFrame(Windows::Impl *owner, const remote::Snapshot &attached) {
    const auto &panel = *owner->expressionPanel;
    auto *runtime = owner->runtime;
    std::array<std::uint8_t, 1024> levels{};
    if (attached.connected) {
        // VPX publishes manual lamps, not the separate bridge chains.
        if (expression::panelFor(attached.profile) != &panel) return {};
        if (panel.direct) {
            expression::Frame frame;
            frame.source = expression::Frame::Source::RemoteWithoutStrips;
            return frame;
        }
        bool speakers = false, rails = false;
        for (const auto &lamp : attached.lamps) {
            wchar_t *end = nullptr;
            const auto id = std::wcstoul(lamp.manualId.c_str(), &end, 10);
            if (!id || *end || id >= levels.size()) continue;
            if (id >= panel.speakers && id < panel.speakers + 69) speakers = true;
            else if (panel.rails && id >= panel.rails && id < panel.rails + 288) rails = true;
            else continue;
            levels[id] = static_cast<std::uint8_t>(std::clamp(lamp.value, 0.0, 255.0));
        }
        auto frame = expression::fromLamps(panel, levels);
        frame.speakersLive = speakers;
        frame.railsLive = rails;
        return frame;
    }
    if (!runtime || !runtime->observedRunning() ||
        expression::panelFor(runtime->profileId()) != &panel) return {};
    if (!panel.direct)
        return runtime->copyLampLevels(levels) ? expression::fromLamps(panel, levels) : expression::Frame{};

    // Bridge strip packages use green, red, blue channel order.
    const auto strips = runtime->expressionStrips();
    expression::Frame frame;
    const auto unpack = [](const auto &channels, auto &pixels) {
        for (size_t i = 0; i < channels.size(); i += 3)
            pixels[i/3] = expression::rgb(channels[i+1], channels[i], channels[i+2]);
    };
    if (strips.unsupported) frame.source = expression::Frame::Source::Unavailable;
    frame.speakersLive = strips.speakersLive;
    frame.railsLive = strips.cabinetLive;
    if (frame.speakersLive) unpack(strips.speakers, frame.speakers);
    if (frame.railsLive) unpack(strips.cabinet, frame.rails);
    return frame;
}

std::vector<remote::DeviceState> liveTopperLamps(Context *context) {
    std::vector<remote::DeviceState> lamps = liveLamps(context);
    lamps.erase(std::remove_if(
        lamps.begin(), lamps.end(), [&](const remote::DeviceState &lamp) {
            return context->playfieldLayout.lamps.count(markerKey(lamp)) == 0;
        }), lamps.end());
    return lamps;
}

remote::Snapshot liveDeviceSnapshot(Context *context,
                                    const remote::Snapshot &attached) {
    (void)attached;
    if (!context || !context->owner->advancedSession) return {};
    return context->owner->advancedSession->observedDeviceSnapshot();
}

std::vector<remote::DeviceState> liveTopperServos(
    Context *context, const remote::Snapshot &fallback) {
    remote::Snapshot snapshot = liveDeviceSnapshot(context, fallback);
    std::vector<remote::DeviceState> result;
    std::copy_if(snapshot.servos.begin(), snapshot.servos.end(),
                 std::back_inserter(result),
                 [&](const remote::DeviceState &servo) {
                     return context->playfieldLayout.servos.count(
                                markerKey(servo)) != 0;
                 });
    return result;
}

std::wstring deviceStateText(const remote::DeviceState &state) {
    if (!state.stateKnown) return L"Unknown";
    if (state.kind == L"RGB_PACKED") {
        wchar_t color[16]{};
        swprintf(color, std::size(color), L"#%06X", static_cast<unsigned>(state.value) & 0xffffffu);
        return color;
    }
    std::wstring text = state.active ? L"ON" : L"off";
    if (state.value != 0.0 || state.active)
        text += L"  " + std::to_wstring(static_cast<int>(state.value));
    return text;
}

namespace {

// Compares text the way a person reads IDs and wire names: digit runs by
// value ("9" before "10", "8-DR-2" before "8-DR-10"), everything else
// case-insensitively.
int compareNatural(const std::wstring &left, const std::wstring &right) {
    size_t a = 0, b = 0;
    while (a < left.size() && b < right.size()) {
        if (iswdigit(left[a]) && iswdigit(right[b])) {
            size_t aEnd = a, bEnd = b;
            while (aEnd < left.size() && iswdigit(left[aEnd])) ++aEnd;
            while (bEnd < right.size() && iswdigit(right[bEnd])) ++bEnd;
            std::wstring_view aDigits(left.data() + a, aEnd - a);
            std::wstring_view bDigits(right.data() + b, bEnd - b);
            aDigits.remove_prefix(
                std::min(aDigits.find_first_not_of(L'0'), aDigits.size()));
            bDigits.remove_prefix(
                std::min(bDigits.find_first_not_of(L'0'), bDigits.size()));
            if (aDigits.size() != bDigits.size())
                return aDigits.size() < bDigits.size() ? -1 : 1;
            if (const int order = aDigits.compare(bDigits)) return order;
            a = aEnd;
            b = bEnd;
            continue;
        }
        const wchar_t l = std::towupper(left[a]);
        const wchar_t r = std::towupper(right[b]);
        if (l != r) return l < r ? -1 : 1;
        ++a;
        ++b;
    }
    if (a < left.size()) return 1;
    if (b < right.size()) return -1;
    return 0;
}

int compareDeviceColumn(const remote::DeviceState &left,
                        const remote::DeviceState &right, int column) {
    // Unknown slots and indexes ("-") sort after every known number.
    const auto known = [](int value) {
        return value < 0 ? std::numeric_limits<int>::max() : value;
    };
    const auto order = [](int leftValue, int rightValue) {
        return leftValue < rightValue ? -1 : (leftValue > rightValue ? 1 : 0);
    };
    switch (column) {
        case 0: return compareNatural(markerKey(left), markerKey(right));
        case 1: return compareNatural(left.address, right.address);
        case 2: return order(known(left.slot), known(right.slot));
        case 3: return order(known(left.index), known(right.index));
        case 4: return compareNatural(left.kind, right.kind);
        case 5:
            if (left.active != right.active) return left.active ? -1 : 1;
            if (left.value != right.value)
                return left.value > right.value ? -1 : 1;
            return 0;
        case 6: return compareNatural(left.name, right.name);
        default: return 0;
    }
}

}  // namespace

void sortDeviceRows(std::vector<remote::DeviceState> *rows, int column,
                    bool ascending) {
    // At rest the list reads like the manual: table by table, IDs ascending.
    std::stable_sort(rows->begin(), rows->end(),
        [](const remote::DeviceState &left,
           const remote::DeviceState &right) {
            const auto leftTable = manualTable(left);
            const auto rightTable = manualTable(right);
            if (leftTable != rightTable) return leftTable < rightTable;
            return compareNatural(markerKey(left), markerKey(right)) < 0;
        });
    if (column < 0) return;
    std::stable_sort(rows->begin(), rows->end(),
        [&](const remote::DeviceState &left,
            const remote::DeviceState &right) {
            const int order = compareDeviceColumn(left, right, column);
            return ascending ? order < 0 : order > 0;
        });
}

// The runtime reports rows per device bus; the inventory shows them per
// manual table. A row's bus is the prefix of its key ("lamp:..."), which both
// the attached-VPX and local-ROM snapshots write.
manual_reference::Family deviceFamily(const remote::DeviceState &state) {
    const std::wstring_view key = state.key;
    if (key.rfind(L"switch:", 0) == 0) return manual_reference::Family::Switch;
    if (key.rfind(L"lamp:", 0) == 0) return manual_reference::Family::Lamp;
    if (key.rfind(L"servo:", 0) == 0) return manual_reference::Family::Servo;
    return manual_reference::Family::Driver;
}

manual_reference::Table manualTable(const remote::DeviceState &state) {
    return manual_reference::tableFor(deviceFamily(state), state.kind,
                                      state.address);
}

std::vector<remote::DeviceState> visibleDevices(
    Context *context, const remote::Snapshot &snapshot) {
    std::vector<remote::DeviceState> rows;
    const int view = context->deviceView;
    const auto wanted = [&](const remote::DeviceState &state) {
        // View 0 is All; the others follow the Table enum in manual order.
        return view == 0 ||
               view == 1 + static_cast<int>(manualTable(state));
    };
    for (const auto *bus : {&snapshot.drivers, &snapshot.switches,
                            &snapshot.lamps, &snapshot.servos})
        std::copy_if(bus->begin(), bus->end(), std::back_inserter(rows),
                     wanted);
    sortDeviceRows(&rows, context->deviceSortColumn,
                   context->deviceSortAscending);
    return rows;
}

void toggleDeviceSort(Context *context, int column) {
    if (context->deviceSortColumn == column) {
        context->deviceSortAscending = !context->deviceSortAscending;
    } else {
        context->deviceSortColumn = column;
        context->deviceSortAscending = true;
    }
    HWND list = GetDlgItem(context->window, IdDeviceList);
    if (HWND header = list ? ListView_GetHeader(list) : nullptr) {
        const int columns = Header_GetItemCount(header);
        for (int index = 0; index < columns; ++index) {
            HDITEMW item{};
            item.mask = HDI_FORMAT;
            if (!Header_GetItem(header, index, &item)) continue;
            item.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if (index == column)
                item.fmt |= context->deviceSortAscending ? HDF_SORTUP
                                                         : HDF_SORTDOWN;
            Header_SetItem(header, index, &item);
        }
    }
    // The rows change order, so the in-place update path must not be used.
    context->deviceRows.clear();
    const remote::Snapshot attached = context->owner->remoteSession
        ? context->owner->remoteSession->snapshot()
        : remote::Snapshot{};
    populateDeviceList(context, liveDeviceSnapshot(context, attached));
}

namespace {

std::wstring activitySession(Context *context, const remote::Snapshot &snapshot) {
    const auto state = context->owner->advancedSession->state();
    return std::to_wstring(static_cast<int>(state.mode)) + L":" + snapshot.profile +
        L":" + std::to_wstring(snapshot.sessionGeneration);
}

void serviceDeviceActivity(Context *context, const remote::Snapshot &snapshot) {
    auto *session = context->owner->advancedSession.get();
    if (snapshot.connected && session) {
        if (context->deviceActivitySession != activitySession(context, snapshot))
            resetDeviceActivity(context, snapshot);
        std::vector<advanced_session::OutputChange> changes;
        std::wstring error;
        if (session->readOutputChangesAfter(context->deviceActivity.cursor(), &changes, &error)) {
            for (const auto &change : changes)
                context->deviceActivity.observe({change.sequence, change.deviceKey,
                    change.active, change.observedMs, change.durationMs, change.value,
                    change.powerKnown, change.operation, change.durationKnown,
                    change.native ? std::optional<std::uint64_t>(change.native->timestampUs) : std::nullopt});
        } else {
            context->deviceActivity.loseHistory(session->outputChangeCursor());
        }
        if (snapshot.deviceHealthKnown &&
            snapshot.droppedDeviceEvents != context->deviceDropBaseline)
            context->deviceActivity.loseHistory(context->deviceActivity.cursor());
    } else {
        context->deviceActivitySession.clear();
    }
    std::wstring status;
    if (!snapshot.connected) status = L"Not connected. Activity is unavailable.";
    else if (context->deviceActivity.incomplete())
        status = L"Incomplete capture: events were lost or rewound. Counts are lower bounds. Reset activity to begin a new observation.";
    else if (!snapshot.deviceHealthKnown)
        status = L"Observed activity only: this runtime does not report capture loss. Update the matching runtime for reliable coverage.";
    else status = L"Activations count observed OFF-to-ON transitions since opening or Reset activity. Recent highlights persist 600 ms; STATE remains live. Motor direction rows in a manual may describe one reported mechanism.";
    if (status != context->deviceActivityStatus) {
        context->deviceActivityStatus = status;
        SetWindowTextW(GetDlgItem(context->window, IdDeviceActivityStatus), status.c_str());
    }
    EnableWindow(GetDlgItem(context->window, IdDeviceResetActivity), snapshot.connected);
}

std::array<std::wstring, 11> deviceCells(Context *context,
                                       const remote::DeviceState &state,
                                       std::uint64_t now) {
    std::array<std::wstring, 11> values{
        !state.manualId.empty() ? state.manualId : state.key,
        state.address, state.slot >= 0 ? std::to_wstring(state.slot) : L"-",
        state.index >= 0 ? std::to_wstring(state.index) : L"-",
        state.kind.empty() ? L"DEVICE" : state.kind,
        context->deviceActivitySession.empty() ? L"Unavailable" : deviceStateText(state),
        state.name, L"-", L"-", L"-", L"-"};
    if (!device_activity::Tracker::supported(state.key)) return values;
    const auto *activity = context->deviceActivity.find(state.key);
    values[7] = (context->deviceActivity.incomplete() ? L">= " : L"") +
        std::to_wstring(activity ? activity->count : 0);
    if (activity && activity->fired) {
        values[8] = context->deviceActivity.recent(state.key, now) ? L"Just fired" :
            std::to_wstring(now >= activity->lastMs ? (now - activity->lastMs) / 1000 : 0) + L" s ago";
        if (activity->durationKnown) values[9] = std::to_wstring(activity->durationMs) + L" ms";
        if (activity->powerKnown) values[10] = std::to_wstring(activity->power) + L" / 255";
    }
    return values;
}

}  // namespace

void resetDeviceActivity(Context *context, const remote::Snapshot &snapshot) {
    if (!snapshot.connected || !context->owner->advancedSession) return;
    context->deviceActivity.reset(context->owner->advancedSession->outputChangeCursor());
    for (const auto *rows : {&snapshot.drivers, &snapshot.servos})
        for (const auto &row : *rows) context->deviceActivity.baseline(row.key, row.active);
    context->deviceDropBaseline = snapshot.droppedDeviceEvents;
    context->deviceActivitySession = activitySession(context, snapshot);
}

void populateDeviceList(Context *context, const remote::Snapshot &snapshot) {
    HWND list = GetDlgItem(context->window, IdDeviceList);
    if (!list) return;
    serviceDeviceActivity(context, snapshot);
    auto rows = visibleDevices(context, snapshot);
    if (context->deviceSortColumn >= 7) {
        const auto sortValue = [&](const remote::DeviceState &row) -> std::uint64_t {
            const auto *activity = context->deviceActivity.find(row.key);
            if (!activity) return 0;
            switch (context->deviceSortColumn) {
                case 7: return activity->count;
                case 8: return activity->lastMs;
                case 9: return activity->durationMs;
                case 10: return activity->powerKnown ? activity->power : 0;
                default: return 0;
            }
        };
        std::stable_sort(rows.begin(), rows.end(), [&](const auto &a, const auto &b) {
            return context->deviceSortAscending ? sortValue(a) < sortValue(b) : sortValue(a) > sortValue(b);
        });
    }
    const auto now = GetTickCount64();
    std::vector<std::array<std::wstring, 11>> cells;
    for (const auto &row : rows) cells.push_back(deviceCells(context, row, now));
    bool sameRows = rows.size() == context->deviceRows.size() &&
        cells.size() == context->deviceCells.size() &&
        ListView_GetItemCount(list) == static_cast<int>(rows.size());
    for (size_t i = 0; sameRows && i < rows.size(); ++i)
        sameRows = rows[i].key == context->deviceRows[i].key;
    if (sameRows) {
        for (size_t i = 0; i < rows.size(); ++i) {
            bool changed = rows[i].active != context->deviceRows[i].active;
            for (size_t column = 0; column < cells[i].size(); ++column) {
                if (cells[i][column] == context->deviceCells[i][column]) continue;
                ListView_SetItemText(list, static_cast<int>(i), static_cast<int>(column), cells[i][column].data());
                changed = true;
            }
            if (changed) ListView_RedrawItems(list, static_cast<int>(i), static_cast<int>(i));
        }
    } else {
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list);
        for (size_t i = 0; i < cells.size(); ++i) {
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = static_cast<int>(i);
            item.pszText = cells[i][0].data();
            const int row = ListView_InsertItem(list, &item);
            for (size_t column = 1; column < cells[i].size(); ++column)
                ListView_SetItemText(list, row, static_cast<int>(column), cells[i][column].data());
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(list, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE);
    }
    context->deviceRows = std::move(rows);
    context->deviceCells = std::move(cells);
}

}  // namespace kiki::native::workspace

#pragma once
#include "RuntimeApi.h"
#include <algorithm>
#include <array>

namespace kiki::native {
template<class Coil, class Batch>
void drainRuntimeOutputs(const RuntimeApi &api, RuntimeDevice *runtime, Coil onCoil, Batch onBatch) {
    // A local ROM host also owns coil delivery. Leaving that queue unread
    // eventually blocks board feedback and switch admission. Diagnostics still
    // come from devbus; consuming delivery must not duplicate their history.
    if (api.pollCoils) {
        std::array<kiki_coil_event_t, 256> coils{};
        for (unsigned batch = 0; batch < 8; ++batch) {
            for (auto &coil : coils) coil.struct_size = sizeof(coil);
            const auto delivered = api.pollCoils(runtime, coils.data(), coils.size());
            for (size_t i=0; i<delivered && i<coils.size(); ++i) onCoil(coils[i]);
            if (delivered < coils.size()) break;
        }
    }
    std::array<kiki_devbus_event_t, 256> events{};
    size_t count = 0;
    do {
        for (auto &event : events) event.struct_size = sizeof(event);
        count = api.pollDevbus(runtime, events.data(), events.size());
        const size_t available = std::min(count, events.size());
        onBatch(events,available);
    } while (count == events.size());
}

struct LightingSample {
    std::array<uint8_t,1024> lamps{}, gi{};
    kiki_output_levels_t levels{};
    bool read(const RuntimeApi &api,RuntimeDevice *runtime,uint64_t after) {
        levels.struct_size = sizeof(levels);
        return api.readOutputLevels(runtime,after,lamps.data(),lamps.size(),gi.data(),gi.size(),
                                    &levels) == KIKI_STATUS_OK;
    }
    bool complete() const {
        // Earlier ABI 9 runtimes expose only the first 256 GI slots.
        return levels.lamp_count == lamps.size() && levels.gi_count >= 256u && levels.gi_count <= gi.size();
    }
};
} // namespace kiki::native

#pragma once

#include "../../host/RuntimeHostTypes.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kiki::native::remote {

// These are the only views allowed to submit background requests. There is
// deliberately no operation string, write payload, callback or HWND here.
enum class DiagnosticView { Guest, Insider, Checkpoints };

struct DiagnosticIdentity {
    std::uint64_t generation = 0;
    bool supported = false;
};

struct DiagnosticData {
    bool threadsReady = false, regionsReady = false;
    std::vector<RuntimeGuestThread> threads;
    std::vector<RuntimeGuestMemoryRegion> regions;
    std::uint64_t topology = 0;
    std::vector<RuntimeIcEvent> events;
    std::uint64_t latest = 0, droppedBefore = 0;
    bool more = false;
    std::vector<std::wstring> checkpoints;
    std::wstring error;
};

struct DiagnosticPoll {
    enum class Status { Unavailable, Reset, Pending, Ready };
    Status status = Status::Unavailable;
    std::unique_ptr<DiagnosticData> data;
};

namespace detail {

enum class Read { Threads, Regions, Events, Checkpoints };
enum class WriteResult { Sent, Busy, Broken };

// send() is nonblocking. A zero result from the adapter means backpressure
// before progress. A partial JSON line must finish or the link is retired
// before any other caller can write. Bound short writes as well as retries.
template<class Send>
WriteResult writeFrame(std::string_view line, Send send) {
    for (unsigned part = 0; part < 8 && !line.empty(); ++part) {
        const int n = send(line);
        if (!n && !part) return WriteResult::Busy;
        if (n <= 0 || static_cast<std::size_t>(n) > line.size()) return WriteResult::Broken;
        line.remove_prefix(static_cast<std::size_t>(n));
        if (line.empty()) return WriteResult::Sent;
    }
    return WriteResult::Broken;
}

inline std::wstring_view capability(DiagnosticView view) {
    switch (view) {
        case DiagnosticView::Guest: return L"guest_system";
        case DiagnosticView::Insider: return L"insider_connected_events";
        case DiagnosticView::Checkpoints: return L"checkpoints";
    }
    return {};
}

inline std::string_view operation(Read read) {
    switch (read) {
        case Read::Threads: return "guest_threads";
        case Read::Regions: return "guest_memory_regions";
        case Read::Events: return "insider_connected_events";
        case Read::Checkpoints: return "checkpoint_list";
    }
    return {};
}

// One slot per view. Session serializes these transitions with publication,
// ownership changes and retirement. The connection thread does the actual I/O.
class Diagnostics {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Status = DiagnosticPoll::Status;

    struct Request {
        std::uint64_t id;
        Read read;
        std::uint64_t after;
    };

    void clear() { slots_ = {}; }
    void reset(DiagnosticView view) { slot(view) = {}; }

    DiagnosticPoll poll(DiagnosticView view, std::uint64_t generation,
                        std::uint64_t after, bool force, Time now) {
        auto &s = slot(view);
        const bool reset = generation != s.generation;
        if (reset || (s.phase != Phase::Idle && after != s.after)) s = {};
        s.generation = generation;
        if (s.phase == Phase::Ready) {
            s.phase = Phase::Idle;
            s.due = now + (s.data->more ? std::chrono::milliseconds(0) : interval(view));
            return {Status::Ready, std::move(s.data)};
        }
        if (s.phase == Phase::Idle && (force || now >= s.due)) {
            s.after = after;
            s.data = std::make_unique<DiagnosticData>();
            s.read = view == DiagnosticView::Guest ? Read::Threads :
                     view == DiagnosticView::Insider ? Read::Events : Read::Checkpoints;
            queue(s, now);
        }
        return {reset ? Status::Reset : Status::Pending, {}};
    }

    // Never sleep, wait for a reply or spin on a full send buffer. An unsent
    // diagnostic yields to input until the next pass or its write deadline.
    template<class TryWrite>
    bool service(Time now, std::uint64_t &nextId, TryWrite tryWrite) {
        for (auto &s : slots_) {
            if (s.phase != Phase::Queued && s.phase != Phase::Waiting) continue;
            if (now >= s.deadline) {
                timeout(s);
                continue;
            }
            if (s.phase != Phase::Queued || now < s.due) continue;
            const auto result = tryWrite(Request{nextId, s.read, s.after});
            if (result == WriteResult::Broken) return false;
            if (result == WriteResult::Busy) {
                // A continuously readable socket can wake select immediately.
                // Do not retry a blocked write on every inbound device event.
                s.due = now + std::chrono::milliseconds(20);
                continue;
            }
            s.id = nextId++;
            s.phase = Phase::Waiting;
            s.deadline = now + std::chrono::seconds(5);
        }
        return true;
    }

    bool find(std::uint64_t id, Request &request) const {
        for (const auto &s : slots_)
            if (s.phase == Phase::Waiting && s.id == id) {
                request = {id, s.read, s.after};
                return true;
            }
        return false;
    }

    // Decoding is done without a lock. A reset, timeout or disconnect can
    // retire the request while it is being decoded, so match the ID again.
    void complete(std::uint64_t id, DiagnosticData result, Time now) {
        for (auto &s : slots_) {
            if (s.phase != Phase::Waiting || s.id != id) continue;
            if (now >= s.deadline) {
                timeout(s);
                return;
            }
            if (s.read == Read::Threads) {
                *s.data = std::move(result);
                s.read = Read::Regions;
                queue(s, now);
                return;
            }
            if (s.read == Read::Regions) {
                s.data->regionsReady = result.regionsReady;
                s.data->topology = result.topology;
                s.data->regions = std::move(result.regions);
                if (!result.error.empty()) s.data->error = std::move(result.error);
            } else {
                *s.data = std::move(result);
            }
            s.phase = Phase::Ready;
            return;
        }
    }

private:
    enum class Phase { Idle, Queued, Waiting, Ready };
    struct Slot {
        std::uint64_t generation = 0, after = 0, id = 0;
        Read read = Read::Threads;
        Phase phase = Phase::Idle;
        Time due{}, deadline{};
        std::unique_ptr<DiagnosticData> data;
    };
    std::array<Slot, 3> slots_{};
    Slot &slot(DiagnosticView view) { return slots_[static_cast<std::size_t>(view)]; }

    static std::chrono::milliseconds interval(DiagnosticView view) {
        return std::chrono::milliseconds(view == DiagnosticView::Guest ? 500 :
                                         view == DiagnosticView::Insider ? 750 : 1000);
    }
    static void queue(Slot &s, Time now) {
        s.id = 0;
        s.phase = Phase::Queued;
        s.due = now;
        s.deadline = now + std::chrono::milliseconds(250);
    }
    static void timeout(Slot &s) {
        s.data->error = s.phase == Phase::Queued
            ? L"VPX is not accepting diagnostic requests. Retrying."
            : L"The VPX diagnostic request timed out. Retrying.";
        s.phase = Phase::Ready;
    }
};

}  // namespace detail
}  // namespace kiki::native::remote

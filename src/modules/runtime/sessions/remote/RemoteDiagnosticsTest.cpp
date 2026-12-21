// Offline fixture. No HWND, sockets, controller, ROM or installed game required.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RemoteDiagnosticDecode.h"

#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>

namespace kiki::native::remote {

using namespace std::chrono_literals;
using View = DiagnosticView;
using Status = DiagnosticPoll::Status;
using Write = detail::WriteResult;

#define CHECK(x) do { if (!(x)) throw std::runtime_error("Failed at line " + std::to_string(__LINE__) + " " #x); } while (0)

struct Wire {
    std::vector<std::string> lines;
    bool stallReads = false;
    bool stallAll = false;
    bool partial = false;
    std::promise<void> *written = nullptr;

    static int send(std::uintptr_t key, std::string_view bytes) {
        auto &wire = *reinterpret_cast<Wire *>(key);
        if (wire.stallAll) return 0;
        if (wire.partial) {
            if (bytes.front() == '{') return 1;
            return 0;
        }
        if (wire.stallReads && bytes.find("runtime_request") != std::string_view::npos)
            return 0;
        wire.lines.emplace_back(bytes);
        if (wire.written) {
            auto *event = std::exchange(wire.written, nullptr);
            event->set_value();
        }
        return static_cast<int>(bytes.size());
    }

    std::uint64_t request(std::size_t index, std::wstring_view operation) const {
        json::Value envelope;
        std::string error;
        CHECK(json::parse(lines.at(index), &envelope, &error));
        CHECK(detail::fieldString(envelope, "operation") == operation);
        const auto id = detail::fieldUnsigned(envelope, "request_id");
        CHECK(id != 0);
        return id;
    }
};

struct RemoteSessionTestAccess {
    static void attach(Session &s, Wire &wire, std::uint64_t generation, bool supported = true) {
        std::lock_guard lock(s.snapshotMutex_);
        ++s.epoch_;
        s.running_ = true;
        s.writeBytes_ = Wire::send;
        s.socket_ = reinterpret_cast<std::uintptr_t>(&wire);
        s.snapshot_ = {};
        s.snapshot_.connected = true;
        s.snapshot_.sessionGeneration = generation;
        s.snapshot_.capabilities = {L"advanced_control"};
        if (supported) {
            s.snapshot_.capabilities.insert(L"guest_system");
            s.snapshot_.capabilities.insert(L"insider_connected_events");
            s.snapshot_.capabilities.insert(L"checkpoints");
        }
    }
    static void removeControl(Session &s) {
        std::lock_guard lock(s.snapshotMutex_);
        s.snapshot_.capabilities.erase(L"advanced_control");
    }
    static std::uint64_t epoch(const Session &s) { return s.epoch_.load(); }
    static bool deliverOld(Session &s, std::uint64_t epoch) {
        return s.acceptLine({epoch, 0, {}, nullptr}, R"({"type":"bye","reason":"obsolete"})");
    }
    static bool pump(Session &s) {
        return s.serviceDiagnostics({s.epoch_.load(), 0, {}, nullptr});
    }
    static bool line(Session &s, const std::string &message) {
        return s.acceptLine({s.epoch_.load(), 0, {}, nullptr}, message);
    }
    static void reply(Session &s, std::uint64_t id, const std::string &result) {
        CHECK(line(s, "{\"type\":\"runtime_response\",\"request_id\":" +
            std::to_string(id) + ",\"ok\":true,\"result\":" + result + "}"));
    }
    static bool empty(Session &s) {
        std::lock_guard lock(s.snapshotMutex_);
        return s.responses_.empty();
    }
};
using Access = RemoteSessionTestAccess;

void supportedAndUnsupported() {
    Wire wire;
    Session s;
    Access::attach(s, wire, 7, false);
    for (auto v : {View::Guest, View::Insider, View::Checkpoints})
        CHECK(s.pollDiagnostic(v, 7).status == Status::Unavailable);
    CHECK(Access::pump(s) && wire.lines.empty());
    s.stop();
    Access::attach(s, wire, 8);
    CHECK(s.pollDiagnostic(View::Guest, 7).status == Status::Unavailable);
    CHECK(s.diagnosticIdentity(View::Guest).supported);
    Access::removeControl(s);
    for (auto v : {View::Guest, View::Insider, View::Checkpoints}) {
        CHECK(!s.diagnosticIdentity(v).supported);
        CHECK(s.pollDiagnostic(v, 8).status == Status::Unavailable);
    }
    CHECK(Access::pump(s) && wire.lines.empty());
    s.stop();
    Access::attach(s, wire, 8);
    CHECK(s.pollDiagnostic(static_cast<View>(99), 8).status == Status::Unavailable);
    CHECK(s.pollDiagnostic(View::Guest, 8).status == Status::Reset);
    CHECK(s.pollDiagnostic(View::Guest, 8, 0, true).status == Status::Pending);
    for (int i = 0; i < 4; ++i) CHECK(Access::pump(s));
    CHECK(wire.lines.size() == 1);
    const auto threads = wire.request(0, L"guest_threads");
    Access::reply(s, threads, R"([{"tid":4,"name":"sample"}])");
    CHECK(!s.pollDiagnostic(View::Guest, 8).data);
    CHECK(Access::pump(s) && wire.lines.size() == 2);
    const auto regions = wire.request(1, L"guest_memory_regions");
    CHECK(threads != regions);
    Access::reply(s, regions, R"({"topology_generation":"18446744073709551614","regions":[{"base":64,"size":256}]})");
    const auto ready = s.pollDiagnostic(View::Guest, 8);
    CHECK(ready.status == Status::Ready && ready.data);
    CHECK(ready.data->threads.size() == 1 && ready.data->threads.front().tid == 4);
    CHECK(ready.data->regions.size() == 1 && ready.data->regions.front().base == 64);
    CHECK(ready.data->topology == UINT64_MAX - 1);
    CHECK(!s.pollDiagnostic(View::Guest, 8).data);
}

void stalledSendAndSwitches() {
    Wire wire;
    Session s;
    Access::attach(s, wire, 10);
    wire.stallReads = true;
    CHECK(s.pollDiagnostic(View::Checkpoints, 10).status == Status::Reset);
    CHECK(Access::pump(s) && wire.lines.empty());
    std::wstring error;
    CHECK(!s.sendSwitch(L"TEST", "down", 0, &error) && !error.empty());
    CHECK(s.requestSwitchInput(true));
    CHECK(Access::line(s, R"({"type":"input_ownership","owner":"attachment"})"));
    CHECK(s.sendSwitch(L"TEST", "down", 0));
    CHECK(Access::pump(s));
    CHECK(s.sendSwitch(L"TEST", "up", 0));
    CHECK(wire.lines.size() == 3);
    CHECK(wire.lines[1] == switchCommand(L"TEST", "down", 0));
    CHECK(wire.lines[2] == switchCommand(L"TEST", "up", 0));
    wire.stallReads = false;
    s.invalidateDiagnostic(View::Checkpoints);
    s.pollDiagnostic(View::Checkpoints, 10);
    CHECK(Access::pump(s));
    CHECK(wire.request(3, L"checkpoint_list") != 0);
    CHECK(s.requestSwitchInput(false));
    CHECK(Access::line(s, R"({"type":"input_ownership","owner":"embedder"})"));
    CHECK(!s.sendSwitch(L"TEST", "down", 0));
    wire.stallAll = true;
    CHECK(!s.requestSwitchInput(true, &error) && !error.empty());
    CHECK(!s.connectionState().connected && !Access::pump(s));
}

void timeoutAndFraming() {
    detail::Diagnostics jobs;
    const auto now = detail::Diagnostics::Time{};
    std::uint64_t next = 1;
    CHECK(jobs.poll(View::Guest, 1, 0, false, now).status == Status::Reset);
    unsigned attempts = 0;
    auto busy = [&](auto) { ++attempts; return Write::Busy; };
    CHECK(jobs.service(now, next, busy));
    for (int i = 0; i < 100; ++i) CHECK(jobs.service(now + 5ms, next, busy));
    CHECK(attempts == 1 && next == 1);
    CHECK(jobs.service(now + 20ms, next, busy));
    CHECK(attempts == 2 && next == 1);
    CHECK(jobs.service(now + 250ms, next, busy));
    auto expired = jobs.poll(View::Guest, 1, 0, false, now + 250ms);
    CHECK(attempts == 2 && expired.data && !expired.data->error.empty());
    CHECK(jobs.poll(View::Guest, 1, 0, false, now + 300ms).status == Status::Pending);
    CHECK(jobs.service(now + 300ms, next, busy) && attempts == 2);
    jobs.poll(View::Guest, 1, 0, true, now + 301ms);
    CHECK(jobs.service(now + 301ms, next, [](auto) { return Write::Sent; }));
    CHECK(jobs.service(now + 5301ms, next, busy));
    expired = jobs.poll(View::Guest, 1, 0, false, now + 5301ms);
    CHECK(expired.data && !expired.data->error.empty());
    CHECK(detail::writeFrame("abc\n", [](auto) { return 2; }) == Write::Sent);
    CHECK(detail::writeFrame("long frame\n", [](auto) { return 1; }) == Write::Broken);
    Wire wire;
    Session s;
    Access::attach(s, wire, 17);
    wire.partial = true;
    s.pollDiagnostic(View::Checkpoints, 17);
    CHECK(!Access::pump(s));
    CHECK(!s.connectionState().connected);
    CHECK(!s.requestSwitchInput(true) && wire.lines.empty());
}

void lateResultsAndReconnect() {
    Wire wire;
    Session s;
    Access::attach(s, wire, 21);
    s.pollDiagnostic(View::Checkpoints, 21);
    CHECK(Access::pump(s));
    const auto old = wire.request(0, L"checkpoint_list");
    const auto oldEpoch = Access::epoch(s);
    s.stop();
    CHECK(!s.diagnosticIdentity(View::Checkpoints).generation);
    CHECK(!Access::pump(s));
    Access::attach(s, wire, 22);
    CHECK(s.pollDiagnostic(View::Checkpoints, 21).status == Status::Unavailable);
    CHECK(s.pollDiagnostic(View::Checkpoints, 22).status == Status::Reset);
    CHECK(Access::pump(s));
    const auto fresh = wire.request(1, L"checkpoint_list");
    CHECK(fresh != old);
    CHECK(!Access::deliverOld(s, oldEpoch));
    CHECK(s.diagnosticIdentity(View::Checkpoints).generation == 22);
    Access::reply(s, old, R"(["retired"])");
    CHECK(!s.pollDiagnostic(View::Checkpoints, 22).data);
    Access::reply(s, fresh, R"(["current"])");
    // A resynchronization between worker completion and UI adoption is
    // equivalent to a reconnect even when the socket itself stays open.
    CHECK(Access::line(s, R"({"type":"event","payload":{"event":"snapshot"}})"));
    CHECK(s.pollDiagnostic(View::Checkpoints, 22).status == Status::Unavailable);
    CHECK(s.pollDiagnostic(View::Checkpoints, 23).status == Status::Reset);
    CHECK(Access::pump(s));
    std::string result;
    std::wstring error;
    CHECK(!s.runtimeRequest("checkpoint_list", "{}", &result, &error, 22));
    CHECK(!error.empty() && wire.lines.size() == 3);
    const auto pending = wire.request(2, L"checkpoint_list");
    s.invalidateDiagnostic(View::Checkpoints);
    Access::reply(s, pending, R"(["stale"])");
    CHECK(!s.pollDiagnostic(View::Checkpoints, 23).data);
    CHECK(Access::pump(s));
    Access::reply(s, wire.request(3, L"checkpoint_list"), R"(["new"])");
    const auto listed = s.pollDiagnostic(View::Checkpoints, 23);
    CHECK(listed.data && listed.data->checkpoints == std::vector<std::wstring>{L"new"});
}

void partialGuestAndErrors() {
    Wire wire;
    Session s;
    Access::attach(s, wire, 12);
    s.pollDiagnostic(View::Guest, 12);
    CHECK(Access::pump(s));
    Access::reply(s, wire.request(0, L"guest_threads"), R"([{"tid":1}])");
    CHECK(Access::pump(s));
    const auto map = wire.request(1, L"guest_memory_regions");
    CHECK(Access::line(s, "{\"type\":\"runtime_response\",\"request_id\":" +
        std::to_string(map) + ",\"ok\":false,\"error\":\"map changed\"}"));
    auto result = s.pollDiagnostic(View::Guest, 12);
    CHECK(result.data && result.data->threadsReady && !result.data->regionsReady);
    CHECK(result.data->error == L"map changed");
    s.pollDiagnostic(View::Guest, 12, 0, true);
    CHECK(Access::pump(s));
    Access::reply(s, wire.request(2, L"guest_threads"), "[]");
    CHECK(Access::pump(s));
    Access::reply(s, wire.request(3, L"guest_memory_regions"),
                  R"({"topology_generation":"18446744073709551616","regions":[]})");
    result = s.pollDiagnostic(View::Guest, 12);
    CHECK(result.data && !result.data->regionsReady && !result.data->error.empty());
}

void boundedLocalPages() {
    struct Event { std::uint64_t sequence; };
    std::array<Event, 2> page{{{41}, {42}}};
    CHECK(ic_events::pageCursor(40, 45, page, 2, true) == 42);
    CHECK(ic_events::pageCursor(40, 45, page, 2, false) == 42);
    CHECK(ic_events::pageCursor(42, 42, page, 0, false) == 42);
    CHECK(!ic_events::pageCursor(42, 45, page, 0, true));
    CHECK(!ic_events::pageCursor(40, 45, page, 3, true));
    CHECK(!ic_events::pageCursor(42, 45, page, 2, false));
    CHECK(!ic_events::pageCursor(40, 41, page, 2, true));
    page[0].sequence = 43;
    page[1].sequence = 44;
    CHECK(ic_events::pageCursor(42, 45, page, 2, true) == 44);
    page[0].sequence = 45;
    CHECK(ic_events::pageCursor(44, 45, page, 1, false) == 45);
}

void cursorAndReorderedReplies() {
    Wire wire;
    Session s;
    Access::attach(s, wire, 3);
    s.pollDiagnostic(View::Insider, 3, 8);
    s.pollDiagnostic(View::Checkpoints, 3);
    CHECK(Access::pump(s) && wire.lines.size() == 2);
    const auto ic = wire.request(0, L"insider_connected_events");
    CHECK(wire.lines[0].find("\"after_sequence\":8") != std::string::npos);
    const auto checkpoints = wire.request(1, L"checkpoint_list");
    Access::reply(s, checkpoints, R"(["first"])");
    CHECK(!s.pollDiagnostic(View::Insider, 3, 8).data);
    Access::reply(s, ic, R"({"events":[{"sequence":9}],"latest_sequence":11,"more":true})");
    auto page = s.pollDiagnostic(View::Insider, 3, 8);
    CHECK(page.data && page.data->latest == 9 && page.data->more);
    CHECK(s.pollDiagnostic(View::Checkpoints, 3).data);
    s.pollDiagnostic(View::Insider, 3, 9);
    CHECK(Access::pump(s) && wire.lines.size() == 3);
    const auto next = wire.request(2, L"insider_connected_events");
    CHECK(wire.lines[2].find("\"after_sequence\":9") != std::string::npos);
    Access::reply(s, next, R"({"events":[{"sequence":9}],"latest_sequence":11})");
    page = s.pollDiagnostic(View::Insider, 3, 9);
    CHECK(page.data && !page.data->error.empty() && page.data->events.empty());
    s.pollDiagnostic(View::Insider, 3, 9, true);
    CHECK(Access::pump(s));
    const auto stale = wire.request(3, L"insider_connected_events");
    s.pollDiagnostic(View::Insider, 3, 50);
    Access::reply(s, stale, R"({"events":[{"sequence":10}],"latest_sequence":10})");
    CHECK(!s.pollDiagnostic(View::Insider, 3, 50).data);
}

void cancelDuringExplicitRequest(bool disconnect) {
    Wire wire;
    Session s;
    Access::attach(s, wire, 5);
    std::promise<void> written;
    auto sent = written.get_future();
    wire.written = &written;
    auto task = std::async(std::launch::async, [&] {
        std::string result;
        std::wstring error;
        return !s.runtimeRequest("checkpoint_list", "{}", &result, &error, 5) &&
               !error.empty() && result.empty();
    });
    CHECK(sent.wait_for(2s) == std::future_status::ready);
    // Waiting for an explicit reply must release the session lock for input.
    CHECK(Access::line(s, R"({"type":"input_ownership","owner":"attachment"})"));
    CHECK(s.sendSwitch(L"TEST", "down", 0));
    CHECK(s.sendSwitch(L"TEST", "up", 0));
    CHECK(task.wait_for(0ms) == std::future_status::timeout);
    if (disconnect)
        CHECK(!Access::line(s, R"({"type":"bye","reason":"test disconnect"})"));
    else
        s.stop();
    CHECK(task.wait_for(1s) == std::future_status::ready);
    CHECK(task.get() && Access::empty(s));
}

void invalidateOnExplicitChange() {
    Wire wire;
    Session s;
    Access::attach(s, wire, 8);
    s.pollDiagnostic(View::Checkpoints, 8);
    CHECK(Access::pump(s));
    const auto oldList = wire.request(0, L"checkpoint_list");
    std::promise<void> written;
    auto sent = written.get_future();
    wire.written = &written;
    auto task = std::async(std::launch::async, [&] {
        std::string result;
        return s.runtimeRequest("checkpoint_save", R"({"name":"sample"})", &result, nullptr, 8);
    });
    CHECK(sent.wait_for(2s) == std::future_status::ready);
    const auto save = wire.request(1, L"checkpoint_save");
    Access::reply(s, oldList, R"(["previous"])");
    Access::reply(s, save, "{}");
    CHECK(task.get());
    CHECK(s.pollDiagnostic(View::Checkpoints, 8).status == Status::Reset);
    CHECK(Access::pump(s));
    CHECK(wire.request(2, L"checkpoint_list") != oldList);
}

}  // namespace kiki::native::remote

int main() {
    using namespace kiki::native::remote;
    try {
        supportedAndUnsupported();
        stalledSendAndSwitches();
        timeoutAndFraming();
        lateResultsAndReconnect();
        partialGuestAndErrors();
        boundedLocalPages();
        cursorAndReorderedReplies();
        cancelDuringExplicitRequest(false);
        cancelDuringExplicitRequest(true);
        invalidateOnExplicitChange();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}

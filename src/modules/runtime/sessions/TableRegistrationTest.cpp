#include "TableRegistration.h"
#include "TableLaunchPreparation.h"
#include "LaunchGate.h"

#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

using namespace kiki::native::table_launch;

static int failures = 0;
static void check(bool condition, const char *name) {
    if (!condition) { std::printf("FAILED: %s\n", name); ++failures; }
}

int main() {
    Result prepared;
    prepared.record = "managed.json";
    check(!prepared.toolkit, "a prepared launch cannot assume the game provides a control server");
    check(classify(false, false) == Registration::Unregistered, "no registration is ordinary");
    check(classify(false, true) == Registration::Unregistered, "validity without registration is ignored");
    check(classify(true, true) == Registration::Valid, "valid registration");
    check(classify(true, false) == Registration::Invalid, "invalid registration does not fall back");

    check(unchanged(false, L"a/1", false, L"a/1"), "ordinary launch stays ordinary");
    check(unchanged(false, L"a/1", false, L"b/2"), "ordinary profile is not checked against itself");
    check(unchanged(true, L"a/1", true, L"a/1"), "same registration and profile");
    check(!unchanged(true, L"a/1", false, L"a/1"), "registration removed during preparation");
    check(!unchanged(false, L"a/1", true, L"a/1"), "registration added during preparation");
    check(!unchanged(true, L"a/1", true, L"b/2"), "registered profile changed during preparation");
    check(!unchanged(true, L"a/1", true, L""), "registered profile cleared during preparation");

    // A launch request never waits for a game: it stops a running one and is refused while one stops.
    {
        namespace gate = kiki::native::launch_gate;
        check(gate::decide({}) == gate::Decision::Proceed, "nothing in the way");
        check(gate::decide({true, false, false, false}) == gate::Decision::StopAndRefuse, "a running game is stopped first");
        check(gate::decide({false, true, false, false}) == gate::Decision::Refuse, "a stopping game refuses the launch");
        check(gate::decide({true, true, false, false}) == gate::Decision::StopAndRefuse, "a new game stops even while an old one stops");
        check(gate::decide({false, false, false, true}) == gate::Decision::Refuse, "a failed teardown refuses once");
        check(gate::decide({true, false, true, false}) == gate::Decision::Refuse, "nothing starts or stops while closing");
        check(gate::decide({false, true, true, true}) == gate::Decision::Refuse, "closing refuses");
        // Every launch, Play and Run ROM alike, decides on counts read at the request.
        check(gate::decide(gate::observe(false, 0, 1, false, false)) == gate::Decision::Refuse,
              "a failure that just happened refuses before the poll copied it");
        check(gate::decide(gate::observe(false, 1, 0, false, false)) == gate::Decision::Refuse,
              "a Run ROM request while a game stops is refused");
        check(gate::decide(gate::observe(false, 0, 0, false, false)) == gate::Decision::Proceed,
              "a Run ROM request with nothing stopping goes ahead");
        check(gate::decide(gate::observe(true, 0, 0, false, false)) == gate::Decision::StopAndRefuse,
              "a Run ROM request stops the running game first");
        // A faulted session no longer runs but is still owned: it is stopped first too.
        check(gate::decide(gate::observe(true, 0, 0, false, false)) == gate::Decision::StopAndRefuse,
              "a faulted session the app still owns is retired before any launch");
    }

    // A prepared launch record goes with the last result that owns it, unless a started process took it.
    std::vector<std::filesystem::path> discarded;
    const LaunchRecord::Discard discard = [&](const std::filesystem::path &record) { discarded.push_back(record); };
    { Result dropped; dropped.owner = std::make_shared<LaunchRecord>("dropped.json", discard); }
    check(discarded == std::vector<std::filesystem::path>{"dropped.json"}, "a dropped result gives its record up");
    {
        Result started;
        started.owner = std::make_shared<LaunchRecord>("started.json", discard);
        auto pending = started.owner, managed = std::move(pending);
        managed->keep();
    }
    check(discarded.size() == 1, "a record a started process took stays");
    {
        // The window closes after the worker's last cancel check, before its result is taken.
        Preparation preparation;
        std::atomic<bool> release{false};
        preparation.start([&](const std::atomic<bool> &) {
            Result result;
            result.owner = std::make_shared<LaunchRecord>("closing.json", discard);
            while (!release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return result;
        });
        preparation.close();
        release = true;
        bool taken = false;
        while (preparation.busy()) {
            if (preparation.take()) taken = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(!taken, "a closing preparation never hands its result on");
        check(discarded.size() == 2 && discarded.back() == "closing.json", "a result dropped at close gives its record up");
    }
    for (const bool committed : {false, true}) {
        Preparation preparation;
        std::atomic<bool> atBoundary{false};
        preparation.start([&](const std::atomic_bool &cancel) {
            Result result;
            atBoundary = true;
            const auto timeout = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (!cancel && std::chrono::steady_clock::now() < timeout)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (!cancel) result.error = L"Timeout";
            else if (!committed) result.error = L"Cancelled";
            return result;
        });
        while (!atBoundary && preparation.busy()) std::this_thread::yield();
        preparation.requestCancel();
        std::unique_ptr<Result> outcome;
        while (preparation.busy()) {
            outcome = preparation.take();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(outcome && outcome->error == (committed ? L"" : L"Cancelled"),
              "cancel preserves the actual publication outcome");
    }
    return failures ? 1 : 0;
}

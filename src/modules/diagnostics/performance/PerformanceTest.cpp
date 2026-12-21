#include "PerformanceModel.h"
#include "PerformanceService.h"
#include "core/Json.h"
#include <cmath>
#include <iostream>
#include <chrono>
#include <fstream>

using namespace kiki::performance;
namespace {
int failures = 0;
void check(bool condition, const char *message) {
    if (!condition) { std::cerr << message << '\n'; ++failures; }
}
}
int main() {
    check(std::abs(utilization(0, 10000000, 1000, 16) - 6.25) < 0.001, "CPU must use whole-machine scale");
    check(utilization(10, 1, 1000, 8) < 0, "Counter reset must be unavailable");
    check(utilization(0, 100, 0, 8) < 0, "Zero interval must be unavailable");
    Sample prior, current; prior.tick = 100; current.tick = 1100;
    Process gadget; gadget.pid = 20; gadget.created = 10; gadget.name = "kiki-gadget.exe";
    Process browser; browser.pid = 21; browser.parent = 20; browser.created = 12; browser.name = "msedgewebview2.exe";
    Process oldBrowser = browser; oldBrowser.pid = 22; oldBrowser.created = 5;
    Process worker = gadget; worker.pid = 23; worker.parent = 20;
    Process vpx = gadget; vpx.pid = 24; vpx.name = "VPinballX64.exe";
    prior.processes = {gadget, browser};
    prior.processes[0].ioKnown = true;
    gadget.ioKnown = true; gadget.readBytes = 4096;
    gadget.cpuTicks = 10000000; browser.created = 15; browser.cpuTicks = 999999999;
    current.processes = {gadget, browser, oldBrowser, worker, vpx};
    deriveProcesses(current, prior, 20, 23, 16);
    check(current.processes[0].cpu == 6.25, "Matching PID and creation time should produce CPU");
    check(current.processes[0].readRate == 4096, "I/O deltas should use the actual elapsed interval");
    check(current.processes[1].cpu < 0, "Reused PID must reset CPU baseline");
    check(current.processes[1].group == "gadget", "Owned browser should join Gadget");
    check(current.processes[2].group == "other", "Older child cannot belong to reused parent PID");
    check(current.processes[3].group == "monitor", "Collector must stay separate from Gadget");
    check(current.processes[4].group == "vpx", "VPX detection");
    current.processes[0].name = "quoted \"name\"\n";
    kiki::native::json::Value parsed;
    check(kiki::native::json::parse(sampleJson(current), &parsed), "Snapshot must be valid escaped JSON");
    check(parsed.find("ram")->isNull(), "Unknown RAM must serialize to null");
    check(validToken(std::wstring(32, L'a')) && !validToken(L"../bad"), "Worker tokens must be bounded hex");
    const auto root = std::filesystem::temp_directory_path() /
        ("kiki-performance-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    {
        Service service(root);
        for (unsigned i = 1; i <= 305; ++i) { current.tick = i; service.publish(current); }
        auto reply = service.request("GET", "snapshot");
        check(kiki::native::json::parse(reply.body, &parsed, nullptr, 4 * 1024 * 1024), "History JSON");
        check(parsed.find("history")->array().size() == 300, "History must be bounded");
        reply = service.request("GET", "snapshot?after=303");
        check(kiki::native::json::parse(reply.body, &parsed, nullptr, 4 * 1024 * 1024) &&
            parsed.find("history")->array().size() == 2, "Incremental history must omit earlier samples");
        check(service.request("GET", "snapshot?after=garbage").status == 400, "Bad cursor rejected");
        check(service.request("GET", "record/start").status == 404, "GET cannot start recording");
        check(service.request("POST", "mark").status == 409, "Markers require a recording");
        check(service.request("POST", "record/start").status == 200 && service.recording(), "Start recording");
        service.publish(current);
        check(service.request("POST", "mark").status == 200, "Recording marker");
        reply = service.request("POST", "record/stop");
        check(!service.recording(), "Stop recording");
        kiki::native::json::parse(reply.body, &parsed, nullptr, 4 * 1024 * 1024);
        const auto recordingFile = std::filesystem::directory_iterator(root)->path();
        std::ifstream log(recordingFile);
        std::string line; unsigned lines = 0;
        while (std::getline(log, line)) { ++lines; check(kiki::native::json::parse(line, &parsed), "Every recording line must parse"); }
        check(lines == 3, "Recording should include metadata, sample and marker");
    }
    std::filesystem::remove_all(root);
    return failures ? 1 : 0;
}

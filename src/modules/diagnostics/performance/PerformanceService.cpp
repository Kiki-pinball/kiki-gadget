#include "PerformanceService.h"
#include <chrono>
#include <charconv>
#include <system_error>

namespace kiki::performance {
namespace {
std::uint64_t now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}
Service::Service(std::filesystem::path directory) : directory_(std::move(directory)), lastRequest_(now()) {}
bool Service::writeRecord(const std::string &line) {
    if (!recording()) return false;
    if (bytesWritten_ + line.size() + 1 > 100 * 1024 * 1024) {
        error_ = "Recording stopped at the 100 MiB limit."; recording_.close(); return false;
    }
    recording_ << line << '\n'; recording_.flush();
    if (!recording_) {
        error_ = "Recording stopped because the file could not be written."; recording_.close(); return false;
    }
    bytesWritten_ += line.size() + 1; return true;
}
void Service::publish(Sample sample) {
    current_ = sampleJson(sample);
    history_.emplace_back(sample.tick, sampleJson(sample, false));
    while (history_.size() > 300) history_.pop_front();
    writeRecord(current_);
}
std::string Service::snapshot(std::uint64_t after) const {
    const auto encodedPath = recordingPath_.u8string();
    const std::string path(reinterpret_cast<const char *>(encodedPath.data()), encodedPath.size());
    std::string result = "{\"schema\":1,\"current\":" + current_ + ",\"recording\":" +
        (recording() ? "true" : "false") + ",\"recordingPath\":" + quote(path) +
        ",\"error\":" + quote(error_) + ",\"history\":[";
    bool first = true;
    for (const auto &[tick, json] : history_) if (tick > after) {
        if (!first) result += ',';
        first = false; result += json;
    }
    return result + "]}";
}
Reply Service::request(const std::string &method, const std::string &route) {
    if (method == "GET" && (route == "snapshot" || route.rfind("snapshot?after=", 0) == 0)) {
        std::uint64_t after = 0;
        if (route.size() > 9) {
            const auto text = route.substr(15);
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), after);
            if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size())
                return {400, "text/plain", "Invalid history cursor"};
        }
        lastRequest_ = now(); return {200, "application/json", snapshot(after)};
    }
    if (method == "POST" && route == "record/start") {
        lastRequest_ = now();
        if (!recording()) {
            std::error_code ec; std::filesystem::create_directories(directory_, ec);
            const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            recordingPath_ = directory_ / ("performance-" + std::to_string(stamp) + ".jsonl");
            recording_.clear(); recording_.open(recordingPath_, std::ios::out | std::ios::binary);
            bytesWritten_ = 0; error_.clear();
            if (!recording()) error_ = "Could not create the recording file.";
            else writeRecord("{\"schema\":1,\"type\":\"performance-recording\",\"cpuScale\":\"whole-machine\",\"intervalMs\":1000}");
        }
        return {recording() ? 200 : 500, "application/json", snapshot(0)};
    }
    if (method == "POST" && route == "record/stop") {
        if (recording()) recording_.close();
        lastRequest_ = now(); return {200, "application/json", snapshot(0)};
    }
    if (method == "POST" && route == "mark") {
        lastRequest_ = now();
        if (!recording()) return {409, "text/plain", "Start a recording before adding a marker."};
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        writeRecord("{\"type\":\"marker\",\"timestamp\":" + std::to_string(stamp) + "}");
        return {200, "application/json", snapshot(0)};
    }
    return {404, "text/plain", "Not found"};
}
} // namespace kiki::performance

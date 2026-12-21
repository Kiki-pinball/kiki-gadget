#pragma once
#include "PerformanceModel.h"
#include <filesystem>
#include <fstream>

namespace kiki::performance {
struct Reply { int status = 200; std::string type = "application/json"; std::string body; };
class Service {
public:
    explicit Service(std::filesystem::path directory);
    void publish(Sample sample);
    Reply request(const std::string &method, const std::string &route);
    bool recording() const { return recording_.is_open(); }
    std::uint64_t lastRequest() const { return lastRequest_; }
private:
    std::filesystem::path directory_, recordingPath_;
    std::deque<std::pair<std::uint64_t, std::string>> history_;
    std::string current_ = "null", error_;
    std::ofstream recording_;
    std::uint64_t lastRequest_ = 0, bytesWritten_ = 0;
    std::string snapshot(std::uint64_t after) const;
    bool writeRecord(const std::string &line);
};
std::string embeddedPerformanceAsset(const wchar_t *name);
} // namespace kiki::performance

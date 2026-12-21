#pragma once
#include "core/AsyncSnapshot.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace kiki::native::table_launch {
// Owns a prepared launch record. The last owner gives the record up unless
// the process it was made for started and took it (keep), so a result that is
// dropped, cancelled or superseded never leaves its record behind.
class LaunchRecord {
public:
    using Discard = std::function<void(const std::filesystem::path &)>;
    LaunchRecord(std::filesystem::path path, Discard discard) : path_(std::move(path)), discard_(std::move(discard)) {}
    LaunchRecord(const LaunchRecord &) = delete;
    LaunchRecord &operator=(const LaunchRecord &) = delete;
    ~LaunchRecord() {
        if (kept_ || path_.empty() || !discard_) return;
        try { discard_(path_); } catch (...) {}
    }
    const std::filesystem::path &path() const { return path_; }
    void keep() { kept_ = true; }
private:
    std::filesystem::path path_;
    Discard discard_;
    bool kept_ = false;
};
struct Result {
    std::filesystem::path record;
    std::wstring error;
    unsigned long long elapsedMs = 0;
    // A prepared host must opt into the control protocol. Ordinary launches
    // have no record and keep their managed loopback connection.
    bool toolkit = false;
    std::string registrationRevision;
    // Set with record; owns its cleanup.
    std::shared_ptr<LaunchRecord> owner;
    // Optional worker output for the completion, such as a chooser's offer.
    std::shared_ptr<const void> detail;
};
// UI owns this handoff. Workers capture immutable launch inputs, never AppState.
// Closing suppresses completion; the UI keeps pumping until the worker drains.
class Preparation {
    kiki::AsyncSnapshot<Result> work_;
    bool closing_ = false;
public:
    using Work = kiki::AsyncSnapshot<Result>::Work;
    bool start(Work work) {
        if (busy() || closing_) return false;
        work_.request(std::move(work)); return true;
    }
    bool busy() const { return work_.busy(); }
    bool closing() const { return closing_; }
    std::unique_ptr<Result> take() { return work_.take(); }
    void close() { closing_ = true; work_.cancel(); }
    // Abandons the running work: it sees the cancel flag and its result is never taken.
    void requestCancel() { work_.requestCancel(); }
    void cancel() { work_.cancel(); }
    void stop() { work_.stop(); }
};
}

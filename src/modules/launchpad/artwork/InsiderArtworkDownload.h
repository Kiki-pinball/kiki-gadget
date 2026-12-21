#pragma once

#include "InsiderArtwork.h"
#include <functional>

namespace kiki::native::insider_artwork {

struct Request {
    Kind kind;
    std::string family;  // Required for badges, empty for the shared avatar gallery.
};

struct Result {
    unsigned cached = 0;
    unsigned saved = 0;
    unsigned unavailable = 0;
    bool cancelled = false;
    std::wstring message;
    bool complete() const { return !cancelled && !unavailable && message.empty(); }
};

using Progress = std::function<bool(const std::wstring &, unsigned)>;

// User action only. No all-games mode, automatic retries, or background queue.
Result download(const std::filesystem::path &data, const Request &request, const Progress &progress);

namespace detail {
struct Response {
    unsigned status = 0;
    std::string body;
    std::wstring error;
};
using Fetch = std::function<Response(const std::wstring &url)>;
using Pace = std::function<void()>;
Result run(const std::filesystem::path &data, const Request &request, const Progress &progress,
           const Fetch &fetch, const Pace &pace);
}  // namespace detail
}  // namespace kiki::native::insider_artwork

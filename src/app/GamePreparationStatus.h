#pragma once

#include <string>
#include <utility>

namespace kiki::gadget_app {

// A failed or canceled attempt is still a completed request. Only a changed
// selection or an explicit retry invalidates it; repainting must not do so.
class GamePreparationStatus {
public:
    bool begin(const std::wstring &request, bool prepare = true) {
        if (matches(request) && (!prepare || preparationRequested_)) return false;
        preparationRequested_ = prepare;
        request_ = request;
        valid_ = true;
        loading_ = prepare && !request.empty();
        error_.clear();
        return true;
    }

    bool finish(const std::wstring &request, std::wstring error = {}) {
        if (!matches(request)) return false;
        loading_ = false;
        error_ = std::move(error);
        return true;
    }

    void invalidate() { valid_ = false; }
    bool matches(const std::wstring &request) const { return valid_ && request == request_; }
    const std::wstring &request() const { return request_; }
    bool loading() const { return loading_; }
    const std::wstring &error() const { return error_; }
    bool canContinue() const { return valid_ && !loading_ && error_.empty(); }

private:
    std::wstring request_, error_;
    bool valid_ = true;
    bool preparationRequested_ = false;
    bool loading_ = false;
};

} // namespace kiki::gadget_app

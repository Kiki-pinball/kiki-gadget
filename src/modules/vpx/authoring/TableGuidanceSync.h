#pragma once
#include "TableGuidanceLibrary.h"
#include <atomic>
#include <memory>
namespace kiki::native::workshop_sync {
struct Result {
    std::atomic<bool> done{false};
    gadget::workshop::Publication publication;
    std::wstring error;
};
// One bounded background check. Never owns a window or requests write access.
std::shared_ptr<Result> begin();
}

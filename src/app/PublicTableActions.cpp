#include "TableActions.h"
#include "KikiGadgetOperations2.h"

#include <stdexcept>

namespace kiki::gadget_app {
const kiki::table_actions::Availability *cardLink(const AppState *, const kiki::native::TableEntry &) {
    return nullptr;
}
}

namespace kiki::table_actions {

const wchar_t *label() { return nullptr; }

struct Choices {};

std::shared_ptr<const Choices> choices(const std::filesystem::path &, const std::filesystem::path &,
                                       const std::filesystem::path &, const std::atomic<bool> &) {
    return {};
}

std::function<std::wstring()> choose(HWND, const Choices &) { return {}; }

Availability availability(const std::filesystem::path &, const std::filesystem::path &, const std::atomic<bool> &) { return {}; }

bool lookup(const std::filesystem::path &, const std::filesystem::path &, bool, std::wstring &, std::wstring &, const std::string &) {
    return false;
}

std::string prepare(const std::filesystem::path &, const std::filesystem::path &, const std::filesystem::path &,
             const std::wstring &, std::filesystem::path &, std::wstring &) { return {}; }

void environment(Environment &, const std::wstring &) {}

bool lease(const std::filesystem::path &, HANDLE, std::wstring &) { return true; }

void discard(const std::filesystem::path &, const std::filesystem::path &) {}

void sweep(const std::filesystem::path &, const std::atomic<bool> &) {}

void systemLaunch(const std::filesystem::path &, const std::filesystem::path &, const std::filesystem::path &,
                  kiki::native::SystemLaunch &, const std::function<bool()> &) {
    throw std::runtime_error("This edition has no linked tables.");
}

}  // namespace kiki::table_actions

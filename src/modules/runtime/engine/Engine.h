#pragma once
#include <kiki_host_catalog.h>
#include <filesystem>
#include <string>
#include <vector>

namespace kiki::engine {
template<typename T> T record() noexcept {
    T value{};
    value.size = sizeof(value);
    value.abi = KIKI_HOST_ABI;
    return value;
}

struct Api {
#define HOST_CALL(name, symbol) decltype(&::kiki_host_##name) name = nullptr;
#include "HostFunctions.inc"
#undef HOST_CALL
};

struct Machine {
    std::string system, id, game, version, title;
    uint32_t formats;
    uint64_t capabilities;
};

// The library is optional at app startup. Resolve the selected edition once,
// outside callback threads. The owner must join readers before closing it.
class Engine final {
    void* library_ = nullptr;
    kiki_host_session* session_ = nullptr;
    Api api_{};
    std::vector<Machine> catalog_;
    std::filesystem::path path_;
    std::string shutdownError_;
    bool stopRead_ = false;
public:
    Engine() = default;
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    static std::filesystem::path locate(const std::filesystem::path& app,
                                        const std::filesystem::path& vpx,
                                        const std::filesystem::path& selected = {});
    bool load(const std::filesystem::path&, std::string& error);
    const std::vector<Machine>& catalog() const noexcept { return catalog_; }
    const std::filesystem::path& path() const noexcept { return path_; }
    const Api& api() const noexcept { return api_; }
    kiki_host_session* session() const noexcept { return session_; }
    int32_t open(const kiki_host_options&) noexcept;
    int32_t start() noexcept;
    // Stops and destroys the session. Stop can return BUSY until callers
    // drain; then close again. A stop the machine could not verify still lets
    // the session be destroyed; its reason stays in shutdownError().
    int32_t close() noexcept;
    // Why the last stop was not clean, or empty after a clean one.
    const std::string& shutdownError() const noexcept { return shutdownError_; }
};
}

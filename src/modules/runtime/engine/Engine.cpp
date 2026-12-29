#include "Engine.h"
#include "EngineBuild.h"
#include <cstring>
#include <set>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace kiki::engine {
namespace fs = std::filesystem;
namespace {
void unload(void* handle) {
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(handle));
#else
    dlclose(handle);
#endif
}

template<class T> bool resolve(void* handle, const char* name, T& function, std::string& error) {
#ifdef _WIN32
    auto address = GetProcAddress(static_cast<HMODULE>(handle), name);
#else
    auto address = dlsym(handle, name);
#endif
    if (!address) {
        error.assign("Missing ").append(name);
        return false;
    }
    static_assert(sizeof(address) == sizeof(function));
    std::memcpy(&function, &address, sizeof(address));
    return true;
}
}

fs::path Engine::locate(const fs::path& app, const fs::path& vpx, const fs::path& selected) {
    const fs::path filename(KIKI_ENGINE_FILE);
    auto valid = [&](const fs::path& p) {
        std::error_code ec;
        return p.is_absolute() && p.filename() == filename && fs::is_regular_file(p, ec);
    };
    if (!selected.empty()) return valid(selected) ? selected : fs::path{};
    for (const auto& folder : {app, app.parent_path(), vpx.parent_path() / "plugins" / "kiki"}) {
        if (valid(folder / filename)) return folder / filename;
    }
    return {};
}

bool Engine::load(const fs::path& candidate, std::string& error) {
    error.clear();
    if (library_) { error = "Engine already selected"; return false; }
    if (candidate.empty() || locate({}, {}, candidate).empty()) {
        error = "Missing " KIKI_ENGINE_FILE;
        return false;
    }
    const auto path = fs::canonical(candidate);
    if (path.filename() != KIKI_ENGINE_FILE) { error = "Wrong engine file"; return false; }
#ifdef _WIN32
    auto handle = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
    auto handle = dlopen(path.c_str(), RTLD_LOCAL | RTLD_NOW);
#endif
    if (!handle) { error = "Cannot load " KIKI_ENGINE_FILE " and its dependencies"; return false; }
    struct Guard {
        void* handle;
        ~Guard() { if (handle) unload(handle); }
    } guard{handle};
#ifdef _WIN32
    wchar_t loaded[32768];
    const auto size = GetModuleFileNameW(handle, loaded, 32768);
    if (!size || size >= 32768 || !fs::equivalent(loaded, path)) {
        error = "Unexpected engine location";
        return false;
    }
#endif
    Api api;
#define HOST_CALL(name, symbol) if (!resolve(handle, symbol, api.name, error)) return false;
#include "HostFunctions.inc"
#undef HOST_CALL
    auto id = record<kiki_host_identity>();
    if (api.get_identity(&id) || !id.library || !id.build || std::strcmp(id.library, KIKI_ENGINE_NAME) ||
        std::strcmp(id.build, buildId) || id.profiles != buildProfiles) {
        error = "Incompatible Kiki engine build";
        return false;
    }
    std::vector<Machine> machines;
    std::set<std::pair<std::string, std::string>> keys;
    for (uint32_t i = 0; i < id.profiles; ++i) {
        auto row = record<kiki_host_profile>();
        if (api.profile_at(i, &row) || row.index != i || !row.system_id || !row.profile_id ||
            !row.game_id || !row.game_version || !row.title || !keys.emplace(row.system_id, row.profile_id).second) {
            error = "Invalid machine catalog";
            return false;
        }
        machines.push_back({row.system_id,row.profile_id,row.game_id,row.game_version,row.title,row.formats,row.capabilities});
    }
    path_ = path;
    catalog_ = std::move(machines);
    api_ = api;
    library_ = handle;
    guard.handle = nullptr;
    return true;
}

int32_t Engine::open(const kiki_host_options& options) noexcept {
    if (!library_ || session_) return KIKI_HOST_WRONG_STATE;
    shutdownError_.clear();
    stopRead_ = false;
    return api_.open(&options, &session_);
}
int32_t Engine::start() noexcept {
    return session_ ? api_.start(session_) : KIKI_HOST_WRONG_STATE;
}
int32_t Engine::close() noexcept {
    if (!session_) return KIKI_HOST_OK;
    auto result = api_.stop(session_);
    if (result) return result;
    if (!stopRead_) {
        // The status keeps the outcome of the stop: read it once, before
        // destroy invalidates the error text it borrows.
        stopRead_ = true;
        try {
            auto status = record<kiki_host_status>();
            if (!api_.get_status(session_, &status) && (status.stop_result || (status.error && *status.error)))
                shutdownError_ = status.error && *status.error ? std::string(status.error)
                    : "the machine reported stop result " + std::to_string(status.stop_result);
        } catch (...) {}
    }
    result = api_.destroy(session_);
    if (!result) session_ = nullptr;
    return result;
}
Engine::~Engine() {
    if (!close() && library_) unload(library_);
}
}

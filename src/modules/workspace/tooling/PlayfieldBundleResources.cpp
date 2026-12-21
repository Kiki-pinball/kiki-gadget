#include "PlayfieldBundleResources.h"
#ifndef KIKI_EMBEDDED_PLAYFIELDS_ONLY
#include "DownloadedTopperProvider.h"
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "ManualDrawing.h"
#include "PlayfieldPython.h"
#include "platform/windows/ApplicationLaunch.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <string>
#include <string_view>

// Generated at configure time from src/app/resources: one RCDATA entry per
// bundle file and per editor page asset, plus an index array. See
// cmake/windows/cmake/Resources.cmake.
#include "LayoutEditorAssets.h"
#include "PlayfieldBundles.h"

namespace {

// Resource memory belongs to this executable and remains mapped for its lifetime.
std::string_view resourceView(const wchar_t *id) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(module, id, MAKEINTRESOURCEW(10));  // RT_RCDATA
    if (!resource) return {};
    HGLOBAL loaded = LoadResource(module, resource);
    const DWORD size = SizeofResource(module, resource);
    const void *data = loaded ? LockResource(loaded) : nullptr;
    if (!data) return {};
    return {static_cast<const char *>(data), size};
}

bool loadResource(const wchar_t *id, std::string *bytes) {
    const auto view = resourceView(id);
    if (view.empty()) return false;
    bytes->assign(view);
    return true;
}

std::string mimeFromName(std::string_view name) {
    auto ends = [&](std::string_view suffix) {
        return name.size() >= suffix.size() &&
               name.compare(name.size() - suffix.size(), suffix.size(),
                            suffix) == 0;
    };
    if (ends(".html")) return "text/html; charset=utf-8";
    if (ends(".js")) return "application/javascript; charset=utf-8";
    if (ends(".css")) return "text/css; charset=utf-8";
    return "application/octet-stream";
}

}  // namespace

namespace kiki::native::playfield_bundles {
namespace {

class EmbeddedProvider : public Provider {
public:
    std::vector<std::string> models() const override {
        std::vector<std::string> found;
        for (const auto &file : kPlayfieldBundleFiles) {
            std::string_view path(file.path);
            const size_t slash = path.find('/');
            if (slash == std::string_view::npos) continue;
            if (path.substr(slash + 1) != "source.json") continue;
            found.emplace_back(path.substr(0, slash));
        }
        std::sort(found.begin(), found.end());
        found.erase(std::unique(found.begin(), found.end()), found.end());
        return found;
    }

    bool read(const std::string &model, const std::string &relative,
              std::string *bytes) const override {
        const std::string wanted = model + "/" + relative;
        for (const auto &file : kPlayfieldBundleFiles)
            if (wanted == file.path) return loadResource(file.id, bytes);
        return readManualDrawing(*this, model, relative, bytes);
    }
};

}  // namespace

const Provider &embeddedProvider() {
    static const EmbeddedProvider provider;
    return provider;
}

std::string prepareDrawing(const std::string &model, const std::atomic<bool> &running) {
    std::string source, script;
    json::Value doc;
    if (!embeddedProvider().read(model, "source.json", &source) ||
        !json::parse(source, &doc) || !doc.find("drawings") ||
        !loadResource(L"KIKI_PLAYFIELD_GENERATOR", &script))
        return "No manual drawing is registered for this model.";
    // Other windows can finish the same request while this one waits.
    std::string png;
    bool complete = true;
    for (const auto &[name, spec] : doc.find("drawings")->object())
        if (!readManualDrawing(embeddedProvider(), model, "artwork/" + name, &png)) complete = false;
    if (complete) return {};
    const auto root = drawingDataRoot();
    if (root.empty()) return "Cannot locate the Kiki data folder.";

    // Both editions share one isolated interpreter. Keep explicit developer
    // overrides separate from the managed runtime.
    namespace fs = std::filesystem;
    fs::path interpreter;
    if (const auto *configured = _wgetenv(L"KIKI_PLAYFIELD_PYTHON"); configured && *configured) {
        interpreter = configured;
    } else {
        const auto runtime = root / "tools/playfield-python/3.14.11";
        const auto error = python::ensure(runtime, running, resourceView);
        if (!error.empty()) return error;
        interpreter = runtime / "python/python.exe";
    }
    if (!running) return "Playfield Tools closed.";
    using application_launch::quoteArgument;
    auto command = quoteArgument(interpreter.wstring()) + L" -I -B -c " +
        quoteArgument(wide(script)) + L" --embedded " + quoteArgument(wide(source)) +
        L" " + quoteArgument(root.wstring());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!interpreter.is_absolute() ||
        !CreateProcessW(interpreter.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, interpreter.parent_path().c_str(), &startup, &process))
        return "Cannot start the local drawing tools.";
    CloseHandle(process.hThread);
    const auto start = GetTickCount64();
    while (running && GetTickCount64() - start < 120000 &&
           WaitForSingleObject(process.hProcess, 100) == WAIT_TIMEOUT) {}
    DWORD result = 1;
    GetExitCodeProcess(process.hProcess, &result);
    CloseHandle(process.hProcess);
    switch (result) {
    case 0: return {};
    case 10: case 11: return "Could not load the local drawing tools.";
    case 12: return "The manual or drawing failed verification. Existing files were preserved.";
    case STILL_ACTIVE: return "The drawing is still being prepared. Reopen the view to check the cache.";
    default: return "Could not prepare the drawing. Check your connection and try again.";
    }
}

const Provider &applicationProvider() {
#ifdef KIKI_EMBEDDED_PLAYFIELDS_ONLY
    return embeddedProvider();
#else
    static const DownloadedTopperProvider provider(&embeddedProvider(), centralDataRoot());
    return provider;
#endif
}

}  // namespace kiki::native::playfield_bundles

namespace kiki::native::layout_editor_server {

AssetResolver embeddedAssets() {
    return [](const std::string &path, std::string *bytes,
              std::string *contentType) -> bool {
        for (const auto &asset : kLayoutEditorAssets) {
            if (path == asset.path) {
                if (!loadResource(asset.id, bytes)) return false;
                *contentType = mimeFromName(path);
                return true;
            }
        }
        return false;
    };
}

}  // namespace kiki::native::layout_editor_server

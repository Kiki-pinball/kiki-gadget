#pragma once

namespace kiki::product {

// Names and identifiers that keep independently installed Gadget builds
// apart. Each executable links exactly one definition of `edition`.
struct Edition {
    const char *plugin;            // VPX plugin library in plugins\kiki
    const wchar_t *widePlugin;
    const wchar_t *dataFolder;     // below the local application data folder
    const wchar_t *instanceScope;  // one interactive UI per user session
    const wchar_t *activation;     // window message raising the running UI
    const char *channel;           // accepted setup and update channel
    bool publicUpdates;            // may replace itself with a public release
    const char *application;       // file name of this executable
    const wchar_t *wideApplication;
    // The name of this edition's own update packages, or nullptr: updateArchive,
    // "v", the version and "-x64.zip" (app/EditionUpdate.h).
    const char *updateArchive;
    // The plugin folder may carry executables beyond the plugin, the runtime
    // and the graphics libraries. Its SHA256SUMS still lists every file.
    bool largerPluginInventory;
};

extern const Edition edition;

// An edition without public updates embeds no update feed: neither the default
// signed feed nor a runtime feed. --check-release-config enforces this.
inline bool embeddedFeedsAllowed(bool publicUpdates, const wchar_t *defaultFeed, bool runtimeFeed) {
    return publicUpdates || (!(defaultFeed && *defaultFeed) && !runtimeFeed);
}

// The matching generated SDK names the runtime and its CPU frontends.
#ifdef _WIN32
inline constexpr char runtime[] = KIKI_ENGINE_NAME ".dll";
inline constexpr wchar_t wideRuntime[] = L"" KIKI_ENGINE_NAME ".dll";
#else
inline constexpr char runtime[] = KIKI_ENGINE_FILE;
inline constexpr wchar_t wideRuntime[] = L"" KIKI_ENGINE_FILE;
#endif
inline constexpr char frontends[] = KIKI_ENGINE_FRONTENDS;

}  // namespace kiki::product

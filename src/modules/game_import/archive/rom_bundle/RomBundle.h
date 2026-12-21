#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace kiki::native::rom_bundle {

struct Manifest {
    std::string gameId;
    std::string version;
    std::string gameSha256;
    std::uint64_t files = 0;
    std::uint64_t bytes = 0;
};

struct Result {
    Manifest manifest;
    std::uint64_t directories = 0;
};

struct Progress {
    unsigned percent = 0;
    std::wstring phase;
    std::wstring currentFile;
};

using ProgressCallback = std::function<bool(const Progress &)>;

bool isPackagePath(const std::wstring &path);
bool inspectPackage(const std::wstring &packagePath,
                    std::wstring *error = nullptr, bool *native = nullptr);
bool extractPackage(const std::wstring &packagePath,
                    const std::wstring &destination, Result *result,
                    std::wstring *error = nullptr,
                    const ProgressCallback &progress = {});

}  // namespace kiki::native::rom_bundle

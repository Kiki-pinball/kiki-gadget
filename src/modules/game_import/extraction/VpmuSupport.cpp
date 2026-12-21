#include "VpmuPrefix.h"
#include "RomSetStage.h"
#include "../archive/rom_set/RomSet.h"
#include "../archive/rom_set/VpmuLibraries.h"
#include "../archive/zip/ZipDetail.h"
#include "../filesystem/ext/Ext.h"
#include "../package/Package.h"

#include <cstdlib>
#include <thread>

namespace kiki::native::vpmu_support {
namespace fs = std::filesystem;
namespace stage = rom_set_install::stage;

fs::path cachePath() {
    fs::path base;
#ifdef _WIN32
    if (const auto *dir = _wgetenv(L"LOCALAPPDATA")) base = dir;
#else
    if (const auto *dir = std::getenv("XDG_CACHE_HOME")) base = dir;
    if (!base.is_absolute()) {
        if (const auto *home = std::getenv("HOME")) base = fs::path(home) / ".cache";
    }
#endif
    if (!base.is_absolute()) return {};
    return base / "Kiki" / "Cache" / "spike2-support-v1.zip";
}

bool readLibrary(const std::wstring &path, const rom_set::GuestLibrary &lib,
                 Prefix &bytes, bool followLinks) {
    std::uint64_t size = 0;
    package::FileDigests hashes;
    return rom_set::readRomSetMember(path, std::string("root/usr/lib/") + lib.name,
        lib.bytes, &bytes, &size, nullptr, followLinks) && size == lib.bytes &&
        package::hashBytes(bytes, &hashes, nullptr) && hashes.sha256 == lib.sha256;
}

std::wstring cached(const fs::path &file) {
    std::error_code ec;
    if (file.empty() || !fs::is_regular_file(fs::symlink_status(file, ec)) ||
        fs::file_size(file, ec) > (18u << 20)) return {};
    const auto path = io::name(file);
    std::vector<rom_set::MemberInfo> members;
    if (!rom_set::listRomSet(path, &members, nullptr) ||
        members.size() != std::size(rom_set::vpmuLibraries)) return {};
    for (const auto &lib : rom_set::vpmuLibraries) {
        std::vector<std::uint8_t> data;
        if (!readLibrary(path, lib, data, false)) return {};
    }
    return path;
}

namespace {
bool downloadVerified(Prefix &bytes, const extract::ProgressCallback &progress,
                      std::wstring &error, const Fetch &fetch) {
    bool cancelled = false;
    unsigned high = 0;
    const auto update = [&](const extract::Progress &p) {
        high = std::max(high, p.percent);
        if (!cancelled && progress && !progress({high, p.phase, p.currentFile})) cancelled = true;
        return !cancelled;
    };
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        bytes.clear();
        error.clear();
        if (attempt) {
            if (!report(update, high, L"Retrying SPIKE 2 support download", error)) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        if (!report(update, high, L"Downloading SPIKE 2 support from Stern (61 MiB)", error)) return false;
        const bool received = fetch(bytes, update, error);
        if (cancelled) { error = L"SPIKE 2 support download cancelled."; return false; }
        if (!received) {
            if (error.empty()) error = L"The SPIKE 2 support download was interrupted.";
            continue;
        }
        package::FileDigests hashes;
        if (bytes.size() == prefixBytes) {
            if (!package::hashBytes(bytes, &hashes, &error)) return false;
            if (hashes.sha256 == prefixHash) return true;
        }
        error = L"SPIKE 2 support failed verification. Retry or choose a local Kiki SPIKE 2 ZIP.";
    }
    return false;
}

// The prefix hash authenticates the local header and deflate bytes before
// decoding. Stop at the end of the second partition. The ZIP's central
// directory and final CRC are deliberately outside this range.
bool expandRoot(const Prefix &bytes, const std::wstring &path,
                const extract::ProgressCallback &progress, std::wstring &error) {
    io::File root;
    if (!root.create(path)) {
        error = L"Cannot create the temporary SPIKE 2 system image.";
        return false;
    }
    zip::detail::Reader reader(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
    zip::detail::Output output;
    std::size_t offset = 0;
    output.open([&](const std::uint8_t *data, std::size_t count) {
        const auto end = std::min(rootEnd, offset + count);
        const auto start = std::max(rootStart, offset);
        if (end > start && !root.write(data + (start - offset), end - start)) {
            error = L"Cannot write the temporary SPIKE 2 system image.";
            return false;
        }
        const auto before = offset * 25 / rootEnd;
        offset = end;
        const auto now = offset * 25 / rootEnd;
        if (before != now && !report(progress, 65 + now, L"Reading the SPIKE 2 system partition", error))
            return false;
        return offset != rootEnd;
    }, rootEnd + 65536);
    std::wstring reason;
    zip::detail::inflate(reader, deflateStart, bytes.size() - deflateStart, &output, &reason);
    if (!error.empty()) return false;
    if (offset != rootEnd || !root.flush()) {
        error = L"Could not read the complete SPIKE 2 system partition.";
        return false;
    }
    return true;
}

bool writeSupport(const std::wstring &root, const std::wstring &output,
                  const extract::ProgressCallback &progress, std::wstring &error) {
    rom_set::Writer writer;
    if (!writer.create(output, &error)) return false;
    unsigned index = 0;
    for (const auto &lib : rom_set::vpmuLibraries) {
        if (!report(progress, 90 + index++ * 9 / std::size(rom_set::vpmuLibraries),
                    L"Verifying SPIKE 2 libraries", error)) return false;
        std::vector<std::uint8_t> data;
        package::FileDigests hashes;
        if (!ext::readFile(root, 0, rootEnd - rootStart, std::string("/usr/lib/") + lib.file, &data, &error) ||
            data.size() != lib.bytes || !package::hashBytes(data, &hashes, &error) || hashes.sha256 != lib.sha256) {
            error = L"Could not verify the SPIKE 2 library " + wide(lib.name) + L".";
            return false;
        }
        if (!writer.addFile(std::string("root/usr/lib/") + lib.name, data.size(), 0755, 0,
                [&](const auto &sink, std::wstring *) { return sink(data.data(), data.size()); },
                &error)) return false;
    }
    return writer.finish(&error);
}
}  // namespace

bool acquire(const fs::path &file, const extract::ProgressCallback &progress,
             std::wstring &error, const Fetch &fetch) {
    error.clear();
    if (!report(progress, 0, L"Checking SPIKE 2 support", error)) return false;
    if (!cached(file).empty()) return true;
    std::error_code ec;
    if (file.is_absolute()) fs::create_directories(file.parent_path(), ec);
    if (!file.is_absolute() || ec) {
        error = L"Cannot open the Kiki support cache. Choose a local Kiki SPIKE 2 ZIP.";
        return false;
    }
    stage::VerificationDirectory work;
    if (!stage::checkSpace(io::name(file.parent_path()), 360u << 20, &error) ||
        !work.reserve(file.parent_path(), &error, L".spike2-support")) return false;
    stage::TemporaryImage root{io::name(work.path / "root.ext")};
    stage::TemporaryImage support{io::name(work.path / "support.zip")};
    {
        Prefix bytes;
        if (!downloadVerified(bytes, progress, error, fetch)) return false;
        if (!expandRoot(bytes, root.path, progress, error)) return false;
    }
    if (!writeSupport(root.path, support.path, progress, error)) return false;
    if (cached(io::path(support.path)).empty()) {
        error = L"The prepared SPIKE 2 support ZIP failed verification.";
        return false;
    }
    if (!report(progress, 99, L"Saving verified SPIKE 2 support", error)) return false;
    // Replace a corrupt cache only after checking the complete new file.
    // Concurrent writers publish identical verified content by atomic rename.
    fs::rename(io::path(support.path), file, ec);
    if (ec && cached(file).empty()) {
        error = L"Cannot save the SPIKE 2 support cache. " + wide(ec.message());
        return false;
    }
    return true;
}

}  // namespace kiki::native::vpmu_support

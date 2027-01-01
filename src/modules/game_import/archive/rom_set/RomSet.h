#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// SPIKE 2 uses the compact VPMU layout. Existing full sets and extracted
// roots remain readable. A single ZIP supplies the executable and system.
namespace kiki::native::rom_set {

struct SetName {
    std::string set;            // dpool_116h
    std::string gameDirectory;  // deadpool_le
    std::string version;        // 1.16.0
    std::string profileGame;    // Kiki's existing installation ID for this directory
};

// Resolve title aliases without loading a runtime or a release catalog.
std::string spike2ProfileGame(const std::string &directory, const std::string &gameId);

// PinMAME's Spike 2 naming (owner 2026-11-27): LE <stem>_<ver>h, Pro
// <stem>_<ver>, Home Edition <stem>_<ver>e, where 1.16.0 is 116. Versions
// without a published set follow the same rule.
bool setNameForGame(const std::string &gameDirectory,
                    const std::string &version, std::string *set);
// Prefer the short name, then use the plugin's exact installation ID.
bool installationName(const std::string &gameDirectory, const std::string &profileGame,
                      const std::string &version, std::string *set);
// The inverse: dpool_116h is deadpool_le 1.16.0.
bool parseSetName(const std::string &set, SetName *name);
// A file named <set>.zip whose set name parses.
bool setNameForPath(const std::wstring &path, SetName *name);
// Also recognize <set>_<edition>.zip. Keep exact parsing for saved-path repair.
bool recognizeSetPath(const std::wstring &path, SetName *name);

inline constexpr char kRootDirectory[] = "root";
inline constexpr char kBootDirectory[] = "boot";
inline constexpr char kReceiptName[] = "boot/receipt.json";
inline constexpr std::size_t kReceiptBytes = 1536;
// One stored receipt, one ZIP64 central entry and the new ZIP64 trailer.
// The original trailer is retained as the central entry's comment.
inline constexpr std::uint64_t kMemberOverhead =
    30 + kReceiptBytes + 46 + 12 + 98 + 2 * (sizeof(kReceiptName) - 1);

// Require the personalized format and compute the exact original Drive SHA-256.
// Only the gateway operator has the key needed to authenticate the identity.
bool memberSourceSha256(const std::wstring &path, std::string *hex, std::wstring *error,
                        const std::function<bool()> &cancelled = {});

// Receives a member's bytes in order; returning false stops the write.
using ByteSink = std::function<bool(const std::uint8_t *data, std::size_t bytes)>;
// Delivers exactly a member's declared bytes to the sink.
using ByteSource = std::function<bool(const ByteSink &sink, std::wstring *error)>;

// Streams a new stored ZIP64-capable set to <output>.kiki-partial and renames
// it into place only when finished; an unfinished set is removed. Names are
// '/'-separated member paths without a trailing slash, checked as the
// runtime checks them. Modes are Linux permission bits; each call adds the
// type bits. Times are seconds since the Unix epoch.
class Writer {
public:
    Writer();
    ~Writer();
    Writer(const Writer &) = delete;
    Writer &operator=(const Writer &) = delete;

    bool create(const std::wstring &output, std::wstring *error);
    bool addDirectory(const std::string &name, std::uint32_t mode,
                      std::uint32_t modified, std::wstring *error);
    bool addSymlink(const std::string &name, const std::string &target,
                    std::uint32_t mode, std::uint32_t modified,
                    std::wstring *error);
    bool addFile(const std::string &name, std::uint64_t bytes,
                 std::uint32_t mode, std::uint32_t modified,
                 const ByteSource &content, std::wstring *error);
    bool hasMember(const std::string &name) const;
    bool finish(std::wstring *error);

private:
    struct State;
    std::unique_ptr<State> state_;
};

// Canonical paths shared by every SPIKE 2 card and full-set conversion.
// The game directory is copied at the top level. Library links become files.
inline constexpr char kSpike2Loader[] = "root/lib/ld-linux.so.3";
inline constexpr const char *kSpike2RootFiles[] = {
    kSpike2Loader,
    "root/lib/libc.so.6",
    "root/lib/libcrypto.so.1.0.0",
    "root/lib/libdl.so.2",
    "root/lib/libgcc_s.so.1",
    "root/lib/libm.so.6",
    "root/lib/libpthread.so.0",
    "root/lib/librt.so.1",
    "root/lib/libtinfo.so.5",
    "root/lib/libusb-1.0.so.0",
    "root/lib/libuuid.so.1",
    "root/lib/libz.so.1",
    "root/usr/lib/libcurl.so.4",
    "root/usr/lib/libfreetype.so.6",
    "root/usr/lib/libgmp.so.10",
    "root/usr/lib/libgnutls.so.28",
    "root/usr/lib/libhogweed.so.2",
    "root/usr/lib/libnettle.so.4",
    "root/usr/lib/libnl-3.so.200",
    "root/usr/lib/libnl-genl-3.so.200",
    "root/usr/lib/libreadline.so.6",
    "root/usr/lib/libstdc++.so.6",
    "root/etc/fstab",
    "root/etc/ld.so.cache",
    "root/usr/local/spike/VERSION.txt",
};

using Progress = std::function<bool(std::uint64_t, std::uint64_t)>;
bool writeCompactSet(const std::wstring &source, const std::wstring &destination,
                     const Progress &progress, std::wstring *error);

struct SetInspection {
    std::uint64_t members = 0;
    std::uint64_t gameOffset = 0;  // archive offset of the game file's bytes
    std::uint64_t gameBytes = 0;
    std::vector<std::string> indexes;
    std::uint16_t elfMachine = 0;
    bool kernel = false;
    bool loader = false;
    // Full sets have writable seeds. Compact sets start with empty state.
    bool selfContained = false;
    bool compact() const { return !selfContained && loader && kernel; }
};

// Checks a ROM set the way the runtime reads it: a ZIP whose members are all
// stored, with a top-level game file. Reads the central directory and the
// game member's local header. Launchers can also request the ELF class
// (1 or 2, zero if unavailable) without reopening and re-indexing the ZIP.
bool inspectRomSet(const std::wstring &path, SetInspection *inspection,
                   std::wstring *error, std::uint8_t *gameElfClass = nullptr);
// Full CRC scan for explicit diagnostics and full-image publication.
bool verifyRomSet(const std::wstring &path, std::wstring *error,
                  const std::function<bool(std::uint64_t, std::uint64_t)> &progress = {});

struct MemberInfo {
    std::string name;  // directories end in '/'
    std::uint64_t bytes = 0;
    bool symlink = false;
    std::uint32_t crc = 0;
};
bool listRomSet(const std::wstring &path, std::vector<MemberInfo> *members,
                std::wstring *error);
// Up to maximumBytes from the start of a stored regular member; memberBytes
// receives its full size. Link resolution is opt-in and confined to root/.
bool readRomSetMember(const std::wstring &path, const std::string &name,
                      std::size_t maximumBytes, std::vector<std::uint8_t> *bytes,
                      std::uint64_t *memberBytes, std::wstring *error,
                      bool followRootLinks = false);

// The Stern root's writable namespaces, which hosts seed into new state.
inline constexpr const char *kMutableNamespaces[] = {
    "connectivity", "data", "tmp", "var/tmp"};

// Copies root/<relative>/ out of a set into destination, which must not
// exist: directories and files as they are, and a link to a file as a copy
// of the file it names inside root/, the way an extracted Gadget root holds
// links. A missing namespace in a compact set starts empty.
bool copyRomSetDirectory(const std::wstring &path, const std::string &relative,
                         const std::wstring &destination, std::wstring *error);

}  // namespace kiki::native::rom_set

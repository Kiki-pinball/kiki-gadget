#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// A game installed as one self-contained ROM set, <set>.zip, named
// using the Spike 2 naming convention. The game folder's files sit at the top
// level; the complete Stern root from the same card sits under root/ (the
// rest of the game partition under root/games/, the boot partition under
// root/mnt/boot/); a Spike 2 kernel appears again as boot/zImage, PinMAME's layout.
// Every member is stored with its Linux mode, so the Kiki runtime reads the
// one file in place as both the game and the sysroot, and hosts seed new
// state from root/<namespace>. The runtime's src/game_library/RomSetNames.h
// holds the same naming rule for the VPX plugin.
namespace kiki::native::rom_set {

struct SetName {
    std::string set;            // dpool_116h
    std::string gameDirectory;  // deadpool_le
    std::string version;        // 1.16.0
    std::string profileGame;    // Kiki's existing installation ID for this directory
};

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
inline constexpr char kProfileMember[] = "kiki-set.txt";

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

// A VPMU game ZIP stays byte-identical. Its small sibling provides the
// writable namespace seeds and the kernel at Kiki's guest mount point.
inline constexpr wchar_t vpmuSuffix[] = L".kiki-system";
struct SetInspection {
    std::uint64_t members = 0;
    std::uint64_t gameOffset = 0;  // archive offset of the game file's bytes
    std::uint64_t gameBytes = 0;
    // Whether root/ carries a Stern root (the mutable namespaces at least);
    // a PinMAME-builder set does not.
    bool selfContained = false;
};

// Checks a ROM set the way the runtime reads it: a ZIP whose members are all
// stored, with a top-level game file. Reads the central directory and the
// game member's local header. Launchers can also request the ELF class
// (1 or 2, zero if unavailable) without reopening and re-indexing the ZIP.
bool inspectRomSet(const std::wstring &path, SetInspection *inspection,
                   std::wstring *error, std::uint8_t *gameElfClass = nullptr);
// SHA-256 of the game member: the runtime's game_sha256 for a set.
bool romSetGameSha256(const std::wstring &path, std::string *hex,
                      std::wstring *error);
// Optional full CRC diagnostic. Installation only inspects the ZIP structure.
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

// Return the companion only for a matching compact set. A bare game ZIP
// stays incomplete and fails the normal system-root checks.
std::wstring systemPath(const std::wstring &image);

// Copies root/<relative>/ out of a set into destination, which must not
// exist: directories and files as they are, and a link to a file as a copy
// of the file it names inside root/, the way an extracted Gadget root holds
// links. Fails when root/<relative>/ is absent.
bool copyRomSetDirectory(const std::wstring &path, const std::string &relative,
                         const std::wstring &destination, std::wstring *error);

}  // namespace kiki::native::rom_set

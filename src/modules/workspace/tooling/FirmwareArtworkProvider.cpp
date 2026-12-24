#include "FirmwareArtworkProvider.h"

#include "modules/game_import/archive/rom_set/RomSet.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

namespace kiki::native::playfield_bundles {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kPrefix = "artwork/firmware:";
constexpr std::string_view kImageRoot = "assets/nuk/images/";
constexpr std::size_t kMaximumArtworkBytes = 8 * 1024 * 1024;

bool memberName(const std::string &relative, std::string *member) {
    if (relative.rfind(kPrefix, 0) != 0) return false;
    std::string candidate = relative.substr(kPrefix.size());
    if (candidate.rfind(kImageRoot, 0) != 0 || candidate.size() < 5 ||
        candidate.substr(candidate.size() - 4) != ".png" ||
        candidate.find('\\') != std::string::npos ||
        candidate.find('\0') != std::string::npos ||
        candidate.find(':') != std::string::npos)
        return false;
    for (std::size_t start = 0; start < candidate.size();) {
        const auto end = candidate.find('/', start);
        const auto part = candidate.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    *member = std::move(candidate);
    return true;
}

bool within(const fs::path &root, const fs::path &candidate) {
    auto child = candidate.begin();
    for (const auto &component : root) {
        if (child == candidate.end() || component != *child) return false;
        ++child;
    }
    return child != candidate.end();
}

bool readFile(const fs::path &path, bool headerOnly, std::string *bytes) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0 || static_cast<std::uint64_t>(length) > kMaximumArtworkBytes ||
        (headerOnly && length < 24))
        return false;
    const std::size_t size = headerOnly ? 24 : static_cast<std::size_t>(length);
    std::string data(size, '\0');
    if (!input.seekg(0).read(data.data(), size)) return false;
    *bytes = std::move(data);
    return true;
}

}  // namespace

FirmwareArtworkProvider::FirmwareArtworkProvider(std::unique_ptr<Provider> base,
                                                 std::wstring gamePath)
    : base_(std::move(base)), gamePath_(std::move(gamePath)) {}

void FirmwareArtworkProvider::setGamePath(std::wstring path) {
    std::lock_guard<std::mutex> lock(gameMutex_);
    library_.reset();
    selectedModel_.clear();
    gamePath_ = std::move(path);
}

void FirmwareArtworkProvider::setLibrary(std::shared_ptr<const GamePaths> library,
                                         std::string model, std::wstring gamePath) {
    std::lock_guard<std::mutex> lock(gameMutex_);
    library_ = library ? std::move(library) : std::make_shared<const GamePaths>();
    selectedModel_ = std::move(model);
    gamePath_ = std::move(gamePath);
}

bool FirmwareArtworkProvider::hasFirmware(const std::string &model) const {
    std::lock_guard<std::mutex> lock(gameMutex_);
    return ((!library_ || selectedModel_ == model) && !gamePath_.empty()) ||
           (library_ && library_->count(model));
}

std::vector<std::string> FirmwareArtworkProvider::models() const {
    return base_->models();
}

bool FirmwareArtworkProvider::read(const std::string &model,
                                   const std::string &relative,
                                   std::string *bytes) const {
    if (base_->read(model, relative, bytes)) return true;
    return readFirmware(model, relative, false, bytes);
}

bool FirmwareArtworkProvider::artworkHeader(const std::string &model,
                                            const std::string &relative,
                                            std::string *header) const {
    if (base_->artworkHeader(model, relative, header)) return true;
    return readFirmware(model, relative, true, header);
}

static bool readGameArtwork(const std::wstring &gamePath, const std::string &member,
                            bool headerOnly, std::string *bytes) {
    // An extracted game keeps its assets beside the ELF. Canonicalize both
    // sides and retain the same containment rule as the native image loader.
    std::error_code failure;
    const fs::path executable = fs::canonical(fs::path(gamePath), failure);
    if (failure || !fs::is_regular_file(executable, failure)) return false;
    if (executable.filename() == "game") {
        const fs::path root = executable.parent_path();
        const fs::path image = fs::canonical(root / fs::path(member), failure);
        return !failure && within(root, image) &&
               fs::is_regular_file(image, failure) && readFile(image, headerOnly, bytes);
    }

    failure.clear();
    std::vector<std::uint8_t> data;
    std::uint64_t memberBytes = 0;
    const std::size_t limit = headerOnly ? 24 : kMaximumArtworkBytes;
    if (!rom_set::readRomSetMember(gamePath, member, limit, &data,
                                   &memberBytes, nullptr) ||
        memberBytes > kMaximumArtworkBytes || (headerOnly ? data.size() != 24
                    : memberBytes != data.size() || data.empty()))
        return false;
    bytes->assign(reinterpret_cast<const char *>(data.data()), data.size());
    return true;
}

bool FirmwareArtworkProvider::readFirmware(const std::string &model,
                                           const std::string &relative,
                                           bool headerOnly, std::string *bytes) const {
    std::string member;
    if (!bytes || !memberName(relative, &member)) return false;
    std::wstring selected;
    std::shared_ptr<const GamePaths> library;
    {
        std::lock_guard<std::mutex> lock(gameMutex_);
        library = library_;
        if (!library || selectedModel_ == model) selected = gamePath_;
    }
    if (!selected.empty() && readGameArtwork(selected, member, headerOnly, bytes)) return true;
    if (!library) return false;
    const auto games = library->find(model);
    if (games != library->end())
        for (const auto &path : games->second)
            if (path != selected && readGameArtwork(path, member, headerOnly, bytes)) return true;
    return false;
}

}  // namespace kiki::native::playfield_bundles

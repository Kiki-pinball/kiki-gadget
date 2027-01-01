#include "ImportPlanDetail.h"
#include "../archive/rom_set/RomSet.h"
#include "../archive/zip/ZipDetail.h"
#include "../extraction/RomSetStage.h"
#include "../images/ImageInput.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace kiki::native;
namespace stage = rom_set_install::stage;

void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

void paths() {
    using namespace importplan::detail;
    const std::wstring unc = LR"(\\server\share\Game Files\card.raw)";
    const std::wstring extended = LR"(\\?\UNC\server\share\Game Files\card.raw)";
    require(absolutePath(LR"(\\server\share\other\..\Game Files\.\card.raw)") == unc,
            "UNC path normalization");
    require(absolutePath(L"//server/share/Game Files/card.raw") == unc, "forward slashes");
    require(resolvedPath(unc) == unc && resolvedPath(extended) == extended, "UNC resolution");
    require(zip::detail::nativePath(unc) == extended &&
            zip::detail::nativePath(extended) == extended, "ZIP native path");
    require(inside(LR"(\\server\share)", extended), "extended cache overlap");
    require(!inside(LR"(\\server\share2)", unc), "separate shares");
    require(absolutePath(L"").empty() && resolvedPath(L"").empty(), "empty input");
    require(absolutePath(LR"(.\card.raw)") == (fs::current_path() / "card.raw").native(),
            "relative path");
}

// The default run is offline. Set KIKI_TEST_UNC_DIR to an existing writable
// share to exercise real SMB I/O with the same synthetic image.
void exercise(const fs::path &parent) {
    stage::VerificationDirectory folder;
    std::wstring error;
    require(folder.reserve(parent, &error, L".kiki-import-test"), "reserve test directory");
    stage::TemporaryImage archive{(folder.path / "test.zip").native()};
    std::array<std::uint8_t, 1024> image{};
    image[510] = 0x55;
    image[511] = 0xaa;
    image[446 + 4] = 0x83;
    image[446 + 8] = image[446 + 12] = 1;
    rom_set::Writer writer;
    require(writer.create(archive.path, &error) &&
            writer.addFile("nested/card.raw", image.size(), 0644, 0, [&](const auto &sink, std::wstring *) {
                return sink(image.data(), image.size());
            }, &error) && writer.finish(&error), "write fixture ZIP");
    const auto directory = folder.path.native();
    require(stage::checkSpace(directory, image.size(), &error), "check destination space");
    const auto plan = importplan::planRomSet(archive.path, directory);
    require(plan.ready && plan.cacheMode == "stream" && plan.selectedMember == "nested/card.raw", "plan ZIP import");
    std::wstring expanded;
    {
        ImageInput input;
        require(input.open(archive.path, {}, {}, directory, &error) && input.temporary(),
                "expand ZIP image");
        expanded = input.path();
        require(fs::path(expanded).parent_path().native() == directory, "temporary file location");
        require(importplan::planRomSet(expanded, directory).ready, "plan raw import");
        ImageInput raw;
        require(raw.open(expanded, {}, {}, directory, &error) && raw.path() == expanded,
                "open raw image");
    }
    require(!fs::exists(expanded), "remove temporary image");

    stage::TemporaryImage cache{(folder.path / "cached.raw").native()};
    stage::TemporaryImage manifest{cache.path + L".spike-extract.json"};
    ImageInput first, second;
    require(first.open(archive.path, cache.path, {}, directory, &error) && !first.reusedCache(),
            "create raw cache");
    require(second.open(archive.path, cache.path, {}, directory, &error) && second.reusedCache(),
            "reuse raw cache");

    const auto unpack = folder.path / "unpack";
    zip::ArchiveResult result;
    require(zip::extractArchive(archive.path, unpack.native(), image.size(), &result, &error) &&
            fs::file_size(unpack / "nested" / "card.raw") == image.size(), "extract ZIP directories");
    require(zip::removeExtractedTree(unpack.native()), "remove ZIP directories");
}
}  // namespace

int main() {
    try {
        paths();
        exercise(fs::temp_directory_path());
        if (const auto *share = _wgetenv(L"KIKI_TEST_UNC_DIR")) exercise(share);
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}

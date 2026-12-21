#include "ImageTools.h"
#include "ImageToolsDetail.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::imagetools {

bool sidx(const std::wstring &imagePath, std::wstring *output,
          std::wstring *error) {
    if (!output) return false;
    detail::LoadedIndex index;
    if (!detail::loadIndex(imagePath, &index, error)) return false;
    *output = detail::renderIndex(index.name, index.header, index.records);
    return true;
}

bool sidxFile(const std::wstring &path, std::wstring *output,
              std::wstring *error) {
    if (!output) return false;
    std::vector<std::uint8_t> raw;
    package::SidxHeader header;
    std::vector<package::SidxRecord> records;
    if (!package::readBoundedFile(path, 64ULL * 1024 * 1024, &raw, error) ||
        !package::parseSidx(raw, &header, &records, error))
        return false;
    *output = detail::renderIndex(fs::path(path).filename().string(), header,
                                  records);
    return true;
}

bool verify(const std::wstring &imagePath, std::uint64_t maximumFiles,
            std::wstring *output, std::uint64_t *bad,
            std::wstring *error) {
    using namespace detail;
    if (!output || !bad) return false;
    LoadedIndex index;
    if (!loadIndex(imagePath, &index, error)) return false;
    const std::size_t limit = maximumFiles
        ? static_cast<std::size_t>(std::min<std::uint64_t>(
              maximumFiles, index.records.size()))
        : index.records.size();
    std::wstring text;
    std::uint64_t good = 0;
    *bad = 0;
    for (std::size_t position = 0; position < limit; ++position) {
        const auto &record = index.records[position];
        std::vector<std::uint8_t> raw;
        std::wstring readError;
        if (!ext::readFile(imagePath, offset(index.gamePartition),
                           bytes(index.gamePartition), "/" + record.path,
                           &raw, &readError)) {
            text += L"MISSING   " + wide(record.path) + L"\r\n";
            ++*bad;
            continue;
        }
        package::FileDigests digest;
        if (!package::hashBytes(raw, &digest, &readError)) {
            setError(error, readError);
            return false;
        }
        if (digest.size != record.size) text += L"SIZE      ";
        else if (digest.md5 != record.md5) text += L"MD5       ";
        else {
            ++good;
            continue;
        }
        text += wide(record.path) + L"\r\n";
        ++*bad;
    }
    text += L"verified " + std::to_wstring(good) +
            L" files (size + md5), " +
            std::to_wstring(*bad) + L" bad\r\n";
    *output = std::move(text);
    return true;
}

bool readGameFileHead(const std::wstring &imagePath,
                      const std::string &fileName, std::size_t maximumBytes,
                      std::vector<std::uint8_t> *output,
                      std::wstring *error) {
    using namespace detail;
    if (!output || fileName.empty() || fileName.find('/') != std::string::npos ||
        fileName.find('\\') != std::string::npos)
        return false;
    image::Inventory inventory;
    const image::Partition *gamePartition = nullptr;
    if (!inspect(imagePath, &inventory, error) ||
        !findGamePartition(imagePath, inventory, &gamePartition, error))
        return false;
    std::vector<std::string> roots;
    if (!ext::rootEntries(imagePath, offset(*gamePartition),
                          bytes(*gamePartition), &roots, error))
        return false;
    for (const std::string &root : roots) {
        const std::string game = "/" + root + "/game";
        if (!ext::pathExists(imagePath, offset(*gamePartition),
                             bytes(*gamePartition), game, false, nullptr))
            continue;
        return ext::readFileHead(imagePath, offset(*gamePartition),
                                 bytes(*gamePartition),
                                 "/" + root + "/" + fileName, maximumBytes,
                                 output, error);
    }
    setError(error, L"The game directory could not be identified.");
    return false;
}

}  // namespace kiki::native::imagetools

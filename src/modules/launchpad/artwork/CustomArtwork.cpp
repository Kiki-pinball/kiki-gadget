#include "CustomArtwork.h"
#include "core/SignedUpdateContract.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::artwork {
bool copyCustomImage(const std::filesystem::path &source,
                      const std::filesystem::path &config,
                      std::filesystem::path *stored, std::wstring *error,
                      bool *created) {
    if (created) *created = false;
    if (!stored || config.empty()) return false;
    std::string digest;
    if (!update::sha256File(source.wstring(), &digest, error)) return false;
    const auto directory = config / L"artwork";
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) { if (error) *error = L"Could not create the custom artwork folder."; return false; }
    const auto target = directory / (wide(digest) + source.extension().wstring());
    std::string previous;
    if (update::sha256File(target.wstring(), &previous, nullptr) && previous == digest) {
        *stored = target; return true;
    }
    if (!CopyFileW(source.c_str(), target.c_str(), TRUE)) {
        if (error) *error = L"Could not copy this image into KikiData.";
        return false;
    }
    *stored = target;
    if (created) *created = true;
    if (error) error->clear();
    return true;
}
}

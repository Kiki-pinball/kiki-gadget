#pragma once

#include "PlayfieldBundleStore.h"

#include <memory>
#include <mutex>
#include <string>

namespace kiki::native::playfield_bundles {

/* Adds declared service-menu images from the selected game without shipping
 * game art in Gadget. A source.json maps the layout's image name to
 * "firmware:assets/nuk/images/<surface>.png". Ordinary bundle files and
 * user overrides retain priority. The selected path can change while the
 * editor's HTTP workers are running, so reads take a snapshot under a lock. */
class FirmwareArtworkProvider final : public Provider {
public:
    explicit FirmwareArtworkProvider(std::unique_ptr<Provider> base,
                                     std::wstring gamePath = {});

    void setGamePath(std::wstring path);
    std::vector<std::string> models() const override;
    bool read(const std::string &model, const std::string &relative,
              std::string *bytes) const override;
    bool artworkHeader(const std::string &model, const std::string &relative,
                       std::string *header) const override;

private:
    bool readFirmware(const std::string &relative, bool headerOnly,
                      std::string *bytes) const;

    std::unique_ptr<Provider> base_;
    mutable std::mutex gameMutex_;
    std::wstring gamePath_;
};

}  // namespace kiki::native::playfield_bundles

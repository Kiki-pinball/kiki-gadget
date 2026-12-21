#pragma once

#include "PlayfieldBundleStore.h"
#include "modules/launchpad/artwork/ArtworkAvailability.h"

namespace kiki::native::playfield_bundles {

// Adds only the pinned optional photos. Layouts and the model catalogue
// remain owned by the base; an outer OverlayProvider retains user priority.
class DownloadedTopperProvider : public Provider {
public:
    DownloadedTopperProvider(const Provider *base, std::filesystem::path data)
        : base_(base), data_(std::move(data)) {}

    std::vector<std::string> models() const override { return base_->models(); }

    bool read(const std::string &model, const std::string &relative,
              std::string *bytes) const override {
        if (base_->read(model, relative, bytes)) return true;
        if (model != "DUNGEONS_AND_DRAGONS_LE") return false;
        for (const auto *pose : {"closed", "mimic", "treasure"}) {
            if (relative != std::string("topper-presentation/") + pose + "-original.jpg") continue;
            if (!artwork::installed(data_, artwork::dnd_topper)) return false;
            return DirectoryProvider(artwork::root(data_, artwork::dnd_topper).wstring())
                .read(model, relative, bytes);
        }
        return false;
    }

private:
    const Provider *base_;
    std::filesystem::path data_;
};

}  // namespace kiki::native::playfield_bundles

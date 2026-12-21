#include "PlayfieldBundleStore.h"

namespace pb = kiki::native::playfield_bundles;

namespace {
const std::string header("\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\1\0\0\0\2\0", 24);

struct Files : pb::Provider {
    mutable int probes = 0, full = 0;
    bool allowed = true;
    std::vector<std::string> models() const override { return {"MODEL"}; }
    bool artworkHeader(const std::string &, const std::string &path, std::string *out) const override {
        ++probes;
        if (!allowed || path != "artwork/playfield.png") return false;
        *out = header;
        return true;
    }
    bool read(const std::string &, const std::string &path, std::string *out) const override {
        if (path == "source.json")
            *out = R"({"artwork":{"playfield.png":"playfield.png","upper.png":"upper.png"}})";
        else if (path == "inventory.json") *out = "{}";
        else if (path == "layout.json")
            *out = R"({"overlays":[{"image":"playfield.png"},{"image":"upper.png"}]})";
        else {
            ++full;
            if (!allowed || path != "artwork/playfield.png") return false;
            *out = header + "pixels";
        }
        return true;
    }
};
}  // namespace

int main() {
    Files files;
    pb::OverlayProvider overlay(&files, L"");
    pb::Store store(&overlay, L"");
    if (store.sessionJson().find(R"("missing_artwork":["upper.png"])") == std::string::npos ||
        files.probes != 2 || files.full) return 1;
    auto model = store.bundleJson("MODEL");
    if (!model || model->find(R"("width":256)") == std::string::npos ||
        model->find(R"("height":512)") == std::string::npos ||
        files.probes != 4 || files.full) return 2;
    if (store.artworkBytes("MODEL", 0) != header + "pixels" ||
        files.full != 1 || files.probes != 4) return 3;
    // A previous successful probe never authorizes a stale or invalid image.
    files.allowed = false;
    if (store.artworkBytes("MODEL", 0) || files.full != 2 || files.probes != 4) return 4;
    if (store.artworkBytes("MODEL", 2) || files.full != 2) return 5;
    return 0;
}

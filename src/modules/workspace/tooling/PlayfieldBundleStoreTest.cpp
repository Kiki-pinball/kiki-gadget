#include "PlayfieldBundleStore.h"
#include "core/Json.h"

namespace pb = kiki::native::playfield_bundles;
namespace json = kiki::native::json;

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
            *out = R"({"title":"Test Game","edition":"LE","artwork":{"playfield.png":"playfield.png","upper.png":"upper.png"},"drawings":{"upper.png":{"width":200,"height":300}}})";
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
    json::Value session;
    if (!json::parse(store.sessionJson(), &session) || files.probes != 2 || files.full) return 1;
    const auto *bundles = session.find("bundles");
    if (!bundles || !bundles->isArray() || bundles->array().size() != 1) return 2;
    const auto *missing = bundles->array()[0].find("missing_artwork");
    if (!missing || !missing->isArray() || missing->array().size() != 1 ||
        missing->array()[0].string() != "upper.png") return 3;
    auto model = store.bundleJson("MODEL");
    json::Value bundle;
    if (!model || !json::parse(*model, &bundle) || files.probes != 4 || files.full) return 4;
    const auto *layers = bundle.find("overlays");
    if (!layers || !layers->isArray() || layers->array().size() != 2) return 5;
    const auto &main = layers->array()[0];
    const auto *width = main.find("width"), *height = main.find("height");
    if (!width || width->numberToken() != "256" || !height || height->numberToken() != "512") return 6;
    const auto *present = main.find("artwork"), *absent = layers->array()[1].find("artwork");
    if (!present || !present->boolean() || !absent || absent->boolean(true)) return 7;
    if (store.artworkBytes("MODEL", 0) != header + "pixels" ||
        files.full != 1 || files.probes != 4) return 8;
    // A previous successful probe never authorizes a stale or invalid image.
    files.allowed = false;
    if (store.artworkBytes("MODEL", 0) || files.full != 2 || files.probes != 4) return 9;
    if (store.artworkBytes("MODEL", 2) || files.full != 2) return 10;
    const auto &entry = bundles->array().front();
    if (entry.find("title")->string() != "Test Game" || entry.find("edition")->string() != "LE" ||
        !entry.find("main_artwork")->boolean() || entry.find("manual_drawing")->boolean()) return 11;
    const auto &upper = layers->array()[1];
    if (main.find("label")->string() != "Main playfield" ||
        upper.find("label")->string() != "Upper playfield" ||
        !upper.find("manual_drawing")->boolean() || upper.find("width")->numberToken() != "200" ||
        upper.find("height")->numberToken() != "300") return 12;

    // Legacy firmware keys stay stable when a manual drawing is added.
    struct Hybrid : Files {
        mutable int firmwareProbes = 0;
        bool hasFirmware(const std::string &) const override { return true; }
        bool artworkHeader(const std::string &model, const std::string &path,
                           std::string *out) const override {
            if (path.find("firmware:") != std::string::npos) ++firmwareProbes;
            return Files::artworkHeader(model, path, out);
        }
        bool read(const std::string &model, const std::string &path, std::string *out) const override {
            if (path == "source.json")
                *out = R"({"artwork":{"Service.PNG":"firmware:assets/nuk/images/Service.png"},"drawings":{"playfield.png":{"image":"Service.PNG"}}})";
            else if (path == "layout.json")
                *out = R"({"overlays":[{"image":"Service.PNG"}]})";
            else if (path == "artwork/firmware:assets/nuk/images/Service.png")
                *out = header + "firmware";
            else return Files::read(model, path, out);
            return true;
        }
    } hybrid;
    pb::Store mixed(&hybrid, L"");
    hybrid.allowed = false;
    if (!json::parse(mixed.sessionJson(), &session) || hybrid.firmwareProbes || hybrid.full) return 13;
    const auto &choice = session.find("bundles")->array().front();
    if (!choice.find("manual_drawing")->boolean() || !choice.find("main_artwork")->boolean()) return 14;
    if (mixed.artworkBytes("MODEL", 0) != header + "firmware" || mixed.artworkBytes("MODEL", 0, true))
        return 15;
    hybrid.allowed = true;
    if (mixed.artworkBytes("MODEL", 0) != header + "pixels" ||
        mixed.artworkBytes("MODEL", 0, true) != header + "pixels") return 16;
    return 0;
}

#include "TopperExportDetail.h"

#include "core/Json.h"
#include "platform/windows/PortableEnvironment.h"

#include <map>
#include <set>

namespace kiki::native::topper_export::detail {
namespace {
namespace fs = std::filesystem;
namespace json = kiki::native::json;

bool imageName(const json::Value &object, std::string *name) {
    const auto *value = object.find("image");
    if (!value || !value->isString()) return false;
    *name = value->string();
    // A presentation can export only flat image names inside its destination.
    // Overlay providers can supply local JSON, so do not accept paths or streams.
    if (name->empty() || name->size() > 128) return false;
    for (const unsigned char character : *name)
        if (!((character >= 'a' && character <= 'z') ||
              (character >= 'A' && character <= 'Z') ||
              (character >= '0' && character <= '9') ||
              character == '-' || character == '_' || character == '.'))
            return false;
    if (name->front() == '.' || name->find("..") != std::string::npos) return false;
    const auto extension = fs::path(*name).extension().string();
    return extension == ".jpg" || extension == ".jpeg" ||
           extension == ".png" || extension == ".webp";
}
}  // namespace

bool exportPresentation(const playfield_bundles::Provider &provider,
                        const std::string &model,
                        const std::wstring &outputDirectory,
                        ExportedTopper *exported, std::wstring *error,
                        bool *handled) {
    std::string layoutText;
    if (!provider.read(model, "topper-presentation/topper-layout.json", &layoutText))
        return false;
    *handled = true;
    auto fail = [&](const std::wstring &detail) {
        if (error) *error = L"The presentation topper for " + wide(model) + L": " + detail;
        return false;
    };
    json::Value layout;
    if (!json::parse(layoutText, &layout, nullptr, 1024 * 1024) || !layout.isObject())
        return fail(L"invalid layout JSON.");
    std::int64_t version = 1;
    if (const auto *value = layout.find("version"); value && !value->integer(&version))
        return fail(L"invalid layout version.");
    if (version != 1 && version != 2) return fail(L"unsupported layout version.");
    std::string baseImage;
    if (!imageName(layout, &baseImage)) return fail(L"invalid artwork filename.");
    std::set<std::string> names{baseImage};
    if (version == 2) {
        if (const auto *states = layout.find("states")) {
            if (!states->isArray() || states->array().size() > 16)
                return fail(L"invalid photo states.");
            for (const auto &state : states->array()) {
                std::string name;
                if (!imageName(state, &name)) return fail(L"invalid state artwork filename.");
                names.insert(name);
            }
        }
    }
    const auto *entries = layout.find(version == 2 ? "letters" : "lamps");
    if (entries && !entries->isArray()) return fail(L"invalid lighting entries.");
    const auto *lights = version == 2 ? layout.find("lights") : nullptr;
    if (lights && (!lights->isArray() || lights->array().size() > 64))
        return fail(L"invalid photo lighting regions.");

    // Validate the complete set before replacing any existing handoff. A missing
    // state must leave the last usable presentation intact, never select the grid.
    std::map<std::string, std::string> images;
    size_t totalBytes = 0;
    for (const auto &name : names) {
        auto &bytes = images[name];
        if (!provider.read(model, "topper-presentation/" + name, &bytes) || bytes.empty())
            return fail(L"missing artwork " + wide(name) + L".");
        totalBytes += bytes.size();
        if (totalBytes > 128u * 1024u * 1024u)
            return fail(L"artwork exceeds the 128 MiB presentation limit.");
    }
    std::error_code directoryError;
    fs::create_directories(fs::path(outputDirectory), directoryError);
    if (directoryError) return fail(L"could not create the output directory.");
    const fs::path layoutPath = fs::path(outputDirectory) / L"topper-layout.json";
    for (const auto &[name, bytes] : images)
        if (!writeWholeFile(fs::path(outputDirectory) / name, bytes, error)) return false;
    // Publish the layout after all of its image dependencies are in place.
    if (!writeWholeFile(layoutPath, layoutText, error)) return false;
    if (exported) {
        exported->layoutPath = layoutPath.wstring();
        exported->artworkPath = (fs::path(outputDirectory) / baseImage).wstring();
        exported->entryCount = (entries ? static_cast<int>(entries->array().size()) : 0) +
            (lights ? static_cast<int>(lights->array().size()) : 0);
    }
    return true;
}

}  // namespace kiki::native::topper_export::detail

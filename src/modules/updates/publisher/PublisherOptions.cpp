#include "Publisher.h"

#include "../../../core/SignedUpdateContract.h"
#include "../policy/ReleaseVersion.h"

#include <algorithm>

namespace kiki::publisher {
namespace {

bool optionalComponentValid(const OptionalComponent &component,
                            std::wstring *error) {
    const bool present = !component.payload.empty() || !component.url.empty() ||
                         !component.revision.empty() ||
                         !component.acceptedHashes.empty();
    if (!present) return true;
    kiki::native::update::BoundLink checkedUrl;
    std::wstring urlError;
    if (component.payload.empty() || component.url.empty() ||
        !hex(component.revision, 40) || component.acceptedHashes.empty() ||
        !kiki::native::update::parseSignedFeedLink(component.url, &checkedUrl,
                                                    &urlError) ||
        std::any_of(component.acceptedHashes.begin(),
                    component.acceptedHashes.end(),
                    [](const std::string &hash) { return !hex(hash, 64); })) {
        if (error)
            *error = urlError.empty()
                ? L"An optional update component is incomplete or invalid."
                : urlError;
        return false;
    }
    return true;
}

}  // namespace

bool parseApp(int count, wchar_t **arguments, AppOptions *options,
              std::wstring *error) {
    for (int index = 2; index < count; ++index) {
        const std::wstring option = arguments[index];
        if (index + 1 >= count) {
            if (error) *error = L"Missing value after " + option + L".";
            return false;
        }
        const std::wstring value = arguments[++index];
        if (option == L"--private") options->privateKey = value;
        else if (option == L"--payload") options->payload = value;
        else if (option == L"--url") options->url = value;
        else if (option == L"--out") options->output = value;
        else if (option == L"--package-metadata") options->packageMetadata = value;
        else if (option == L"--machine-package") options->machinePackagePayload = value;
        else if (option == L"--machine-package-url") options->machinePackageUrl = value;
        else if (option == L"--installer") options->installerPayload = value;
        else if (option == L"--installer-url") options->installerUrl = value;
        else if (option == L"--vpx-package") options->vpxPackagePayload = value;
        else if (option == L"--vpx-package-url") options->vpxPackageUrl = value;
        else if (option == L"--development-vpx-package") options->developmentVpxPackagePayload = value;
        else if (option == L"--development-vpx-package-url") options->developmentVpxPackageUrl = value;
        else if (option == L"--version") options->version = utf8(value);
        else if (option == L"--revision")
            options->revision = lower(utf8(value));
        else if (option == L"--summary") options->summary = utf8(value);
        else if (option == L"--accept")
            options->acceptedHashes.push_back(lower(utf8(value)));
        else if (option == L"--runtime-payload") options->runtime.payload = value;
        else if (option == L"--runtime-url") options->runtime.url = value;
        else if (option == L"--runtime-revision")
            options->runtime.revision = lower(utf8(value));
        else if (option == L"--runtime-accept")
            options->runtime.acceptedHashes.push_back(lower(utf8(value)));
        else if (option == L"--plugin-payload") options->plugin.payload = value;
        else if (option == L"--plugin-url") options->plugin.url = value;
        else if (option == L"--plugin-revision")
            options->plugin.revision = lower(utf8(value));
        else if (option == L"--plugin-accept")
            options->plugin.acceptedHashes.push_back(lower(utf8(value)));
        else {
            if (error) *error = L"Unknown app option: " + option;
            return false;
        }
    }
    const bool versionValid =
        kiki::native::update_policy::validReleaseVersion(options->version);
    kiki::native::update::BoundLink checkedUrl;
    std::wstring urlError;
    if (options->privateKey.empty() || options->payload.empty() ||
        options->url.empty() || options->output.empty() || !versionValid ||
        !hex(options->revision, 40) || options->summary.empty() ||
        // The first release has no installed predecessor, so no --accept.
        options->summary.size() > 2000 ||
        !kiki::native::update::parseSignedFeedLink(options->url, &checkedUrl,
                                                    &urlError) ||
        std::any_of(options->acceptedHashes.begin(),
                    options->acceptedHashes.end(),
                    [](const std::string &hash) { return !hex(hash, 64); })) {
        if (error)
            *error = urlError.empty()
                ? L"The app update options are incomplete or invalid."
                : urlError;
        return false;
    }
    if (!options->installerPayload.empty() || !options->installerUrl.empty()) {
        if (options->installerPayload.empty() || options->installerUrl.empty() ||
            !kiki::native::update::parseSignedFeedLink(options->installerUrl, &checkedUrl, error)) {
            if (error && error->empty()) *error = L"Both --installer and --installer-url are required.";
            return false;
        }
    }
    if (!options->vpxPackagePayload.empty() || !options->vpxPackageUrl.empty()) {
        if (options->vpxPackagePayload.empty() || options->vpxPackageUrl.empty() ||
            !kiki::native::update::parseSignedFeedLink(options->vpxPackageUrl, &checkedUrl, error)) {
            if (error && error->empty()) *error = L"Both --vpx-package and --vpx-package-url are required.";
            return false;
        }
    }
    if (!options->developmentVpxPackagePayload.empty() || !options->developmentVpxPackageUrl.empty()) {
        if (options->vpxPackagePayload.empty() || options->developmentVpxPackagePayload.empty() ||
            options->developmentVpxPackageUrl.empty() ||
            !kiki::native::update::parseSignedFeedLink(options->developmentVpxPackageUrl, &checkedUrl, error)) {
            if (error && error->empty())
                *error = L"Development packages require a stable package and both development package arguments.";
            return false;
        }
    }
    return optionalComponentValid(options->runtime, error) &&
           optionalComponentValid(options->plugin, error);
}

}  // namespace kiki::publisher

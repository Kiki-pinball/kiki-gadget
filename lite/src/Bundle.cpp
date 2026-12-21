#include "Platform.h"
#include "Strings.h"
#include "modules/game_import/package/Package.h"
#include "platform/ImportFile.h"

namespace kiki::lite {
#ifdef LITE_BUNDLE_SIZE
extern "C" const unsigned char kiki_lite_bundle[LITE_BUNDLE_SIZE];
#endif

bool hasBundle() {
#ifdef LITE_BUNDLE_SIZE
    return true;
#else
    return false;
#endif
}

bool unpackBundle(const fs::path &destination, Task &task, std::wstring &error) {
#ifdef LITE_BUNDLE_SIZE
    using namespace native;
    const auto archive = destination.parent_path() / "bundle";
    if (!task.report(0, strings::readingBundle)) { error = strings::cancelled; return false; }
    {
        io::File output;
        if (!output.create(io::name(archive)) ||
            !output.write(kiki_lite_bundle, sizeof kiki_lite_bundle) || !output.flush()) {
            error = strings::writeBundleError;
            return false;
        }
    }
    package::FileDigests digest;
    if (!package::hashFile(io::name(archive), &digest, &error) ||
        digest.size != sizeof kiki_lite_bundle || digest.sha256 != LITE_BUNDLE_SHA256) {
        error = strings::badBundle;
        return false;
    }
    if (task.cancelled) { error = strings::cancelled; return false; }
#ifdef _WIN32
    return platform::unpackSupport(archive, destination, task, error);
#else
    return platform::unpackBundledTar(archive, destination, task, error);
#endif
#else
    (void)destination;
    (void)task;
    error = strings::badBundle;
    return false;
#endif
}
} // namespace kiki::lite

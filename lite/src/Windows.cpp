#include "Platform.h"
#include "Strings.h"
#include "Staging.h"
#include "VpxProgress.h"

#include "modules/updates/download/Download.h"
#include "platform/windows/PortableEnvironment.h"
#include <winhttp.h>
#include "modules/vpx/setup/VisualPinballUpdate.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/updates/sources/RuntimeUpdates.h"

namespace kiki::lite {
const wchar_t *hostSelectionHint() { return strings::winHostHint; }

namespace platform {
using namespace native;
namespace vpx = visual_pinball_update;

// Gadget's existing download API returns a human-readable error. Match the
// exact WinHTTP diagnostic using its own localized formatter, never arbitrary
// numbers embedded in a path, an HTTP status or a checksum.
void explainLookupFailure(Task &task, std::wstring &error) {
    if (task.cancelled || error != L"The HTTPS request failed: " +
                                     windowsError(ERROR_WINHTTP_NAME_NOT_RESOLVED)) return;
    task.downloadInterrupted = true;
    error = strings::winDns;
}

std::vector<std::uint64_t> version(const fs::path &executable) {
    if (!io::equalCase(executable.filename().wstring(), L"VPinballX_BGFX64.exe")) return {};
    return vpx::installedVersion(executable.wstring());
}

bool hasKiki(const Installation &host) {
    return vpxsetup::inspect(host.executable.wstring()).ready() &&
           !runtime_updates::needsMatchingRuntime(host.plugins / "kiki");
}

bool unpackHost(const fs::path &work, const fs::path &destination, Task &task, std::wstring &error) {
    const auto host = vpx::publicHost();
    std::wstring archive, executable;
    bool created = false;
    const auto report=vpxProgress(task);
    if (!vpx::obtainArchive(host, work.wstring(), {}, &task.cancelled, &archive, &error, report)) {
        explainLookupFailure(task,error);
        return false;
    }
    return vpx::installIntoNewDirectory(archive, host, destination.wstring(), {}, &task.cancelled,
                                         &executable, &created, &error, false, report);
}

bool unpackSupport(const fs::path &source, const fs::path &destination, Task &task, std::wstring &error,
                   unsigned start) {
    std::vector<zip::ArchiveMember> members;
    if (!zip::inspectArchive(source.wstring(), &members, &error) ||
        !vpxsetup::validateInitialArchive(members, &error)) return false;
    zip::ArchiveResult result;
    return zip::extractArchive(source.wstring(), destination.wstring(), 2ULL << 30, &result, &error,
        [&](auto done, auto total, auto count, auto files) {
            return task.report(progress::span(start,83,done,total),strings::unpackKiki,
                               progress::files(count,files,progress::bytes(done,total)));
        });
}

bool transferCard(const Image &image, const fs::path &file, Task &task, std::wstring &error) {
    ResumableDownloadResult result;
    const auto name=image.title+L" "+image.version;
    if (!task.report(1,strings::downloadingCard,name)) { error=strings::cancelled; return false; }
    const bool ok = downloadResumableFile(image.url, file.wstring(), image.bytes, image.sha1Hex, &result, &error,
        [&](std::uint64_t done) {
            if (image.bytes && done==image.bytes) return task.report(39,strings::verifyingCard,name);
            return task.report(progress::span(1,39,done,image.bytes),strings::downloadingCard,
                               progress::bytes(done,image.bytes)+L"  \u00b7  "+name);
        });
    if (!ok) explainLookupFailure(task,error);
    return ok;
}
} // namespace platform
} // namespace kiki::lite

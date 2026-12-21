#include "UpdateProgress.h"
#include "../../../core/ProductEdition.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace kiki::native::update_progress {
namespace {

std::wstring megabytes(std::uint64_t bytes) {
    std::wostringstream output;
    output << std::fixed << std::setprecision(1)
           << static_cast<double>(bytes) / (1024.0 * 1024.0) << L" MB";
    return output.str();
}

}  // namespace

bool isDeterminate(const State &state) {
    return state.phase == Phase::Downloading && state.totalBytes != 0;
}

unsigned percentage(const State &state) {
    if (!isDeterminate(state)) return 0;
    const std::uint64_t completed =
        std::min(state.completedBytes, state.totalBytes);
    return static_cast<unsigned>(completed * 100 / state.totalBytes);
}

std::wstring description(const State &state) {
    switch (state.phase) {
        case Phase::CheckingFeed:
            return L"Checking the signed update feed...";
        case Phase::VerifyingFeed:
            return L"Verifying the publisher signature and release details...";
        case Phase::ComparingInstalled:
            return L"Comparing this copy of Gadget with the verified release...";
        case Phase::Downloading: {
            const std::wstring name = state.fileName.empty()
                ? std::wstring(kiki::product::edition.wideApplication) : state.fileName;
            if (!state.totalBytes) return L"Downloading " + name + L"...";
            return L"Downloading " + name + L"  |  " +
                megabytes(state.completedBytes) + L" of " +
                megabytes(state.totalBytes) + L"  |  " +
                std::to_wstring(percentage(state)) + L"%";
        }
        case Phase::VerifyingPayload:
            return L"Verifying the downloaded " +
                (state.fileName.empty() ? std::wstring(L"update file")
                                        : state.fileName) +
                L"...";
        case Phase::PreparingRestart:
            return L"Preparing the verified update and rollback plan...";
        case Phase::Restarting:
            return L"Restarting Kiki to install the verified update...";
    }
    return L"Working on the update...";
}

}  // namespace kiki::native::update_progress

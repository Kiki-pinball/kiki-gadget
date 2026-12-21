#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "RuntimeFileSupport.h"
#include "../../../platform/windows/CentralDataRoot.h"

#include <filesystem>
#include <fstream>

namespace kiki::native::detail {

bool reconnectCentralGameData(const std::wstring &statePath,
                              const std::wstring &dataRoot, std::wstring *error) {
    namespace fs = std::filesystem;
    if (error) error->clear();
    // Custom stores retain their explicit ownership. Only the app's central
    // store can replace one of its former portable references.
    if (statePath.empty() || !isCentralDataReference(dataRoot, {})) return true;
    struct Reference { const wchar_t *file; const wchar_t *relative; };
    bool ok = true;
    for (const auto &reference : {
             Reference{L"player_store.conf", L"config/insider-connected-players.json"},
             Reference{L"achievement_history.conf", L"achievement-history"},
             Reference{L"high_scores.conf", L"high-scores"}}) {
        const auto pointer = fs::path(statePath) / L"local_ic" / reference.file;
        std::error_code ec;
        const bool exists = fs::exists(pointer, ec);
        if (!exists && !ec) continue;
        std::wstring problem;
        if (ec || !fs::is_regular_file(pointer, ec) || ec ||
            fs::file_size(pointer, ec) > 32768 || ec) {
            problem = L"The data reference could not be inspected.";
        } else {
            std::ifstream input(pointer, std::ios::binary);
            const std::string raw((std::istreambuf_iterator<char>(input)), {});
            const auto previous = fs::path(wide(trimDataReference(raw)));
            const auto next = (fs::path(dataRoot) / reference.relative).lexically_normal();
            if (!input || input.bad()) {
                problem = L"The data reference could not be read.";
            } else if (!isCentralDataReference(previous, reference.relative)) {
                if (!replacesPortableDataReference(previous, next, reference.relative)) {
                    problem = L"A different data store is configured; its reference was preserved.";
                } else {
                    input.close();
                    const auto text = utf8(next.generic_wstring());
                    if (!writeFileReplacing(pointer, reinterpret_cast<const BYTE *>(text.data()),
                                            static_cast<DWORD>(text.size()), &problem) && problem.empty())
                        problem = L"The data reference could not be replaced.";
                }
            }
        }
        if (!problem.empty()) {
            ok = false;
            if (error) {
                if (!error->empty()) *error += L"\n";
                *error += pointer.wstring() + L": " + problem;
            }
        }
    }
    return ok;
}

}  // namespace kiki::native::detail

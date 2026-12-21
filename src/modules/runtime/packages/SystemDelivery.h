#pragma once
#include "core/SignedUpdateContract.h"
#include "modules/updates/download/UpdateProgress.h"
#include "modules/download_accounts/SharedLibraryAccess.h"
#include "modules/game_import/extraction/RawImageExtraction.h"
#include <atomic>
#include <filesystem>

namespace kiki::native::systems {
struct NativeGamePackage;
// Only a managed package explicitly listing this exact game payload may
// replace a bundled backend. The original game receipt remains unchanged.
bool useInstalledBinding(const std::filesystem::path &systemsRoot, NativeGamePackage &game);
struct SystemOffer {
    update::NativeBackend backend;
    std::wstring account, file;
    std::string installed;
    int row = -1;
};
using SystemOffers = std::map<std::string, SystemOffer>;
SystemOffers systemOffers(google_drive::Session &, const json::Value &, const google_drive::Grants &,
                          const std::atomic<bool> &, bool &partial);
bool inspectDelivery(const std::filesystem::path &vpx, SystemOffer &offer, bool manual);
bool installDelivery(const std::wstring &data, const std::filesystem::path &vpx, const SystemOffer &offer,
                     const std::atomic<bool> &cancel, std::wstring &error,
                     const update_progress::Notify &progress = {});
void verifySystemInventory(const std::filesystem::path &, const std::string &, const extract::ProgressCallback &);
void validateSystemProfile(const std::filesystem::path &, const std::string &);
}

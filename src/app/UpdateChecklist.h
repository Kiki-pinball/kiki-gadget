#pragma once
#include "UpdatePreviewWindow.h"
#include "EditionUpdate.h"
#include "modules/updates/sources/PipelineUpdate.h"
#include "modules/download_accounts/SharedLibraryAccess.h"
#include "modules/runtime/packages/SystemDelivery.h"
#include "modules/updates/sources/DriveArtifactCatalog.h"
#include "modules/vpx/setup/VisualPinballBuild.h"
#include <vector>
#include <map>

namespace kiki::gadget_app {
struct AvailableUpdates;
void startChecklistGadgetUpdate(AppState *state,const std::wstring &acceptedFeed,
    const std::wstring &summary, bool warning, bool support);

namespace checklist {
using namespace native::update_preview;
struct Source {
    std::wstring data, vpx, config, feed;
    std::vector<std::wstring> roots;
};
struct Catalog {
    Model model;
    native::pipeline::Build gadgetBuild;
    // The edition's own update, when it has one; it replaces the public sources.
    edition_update::Offer edition;
    std::wstring acceptedFeed;
    std::string envelope;
    native::update::Contract contract;
    native::visual_pinball_update::VpxBuild vpx;
    struct Runtime {
        std::string system;
        std::vector<std::wstring> targets;
        std::string revision;
    };
    std::map<int,Runtime> runtimes;
    std::string sharedBuild;
    bool manual = false;
    bool sharedAccess = false;
    native::google_drive::Grants systems;
    native::systems::SystemOffers deliveries;
    bool installShared = false;
    std::map<std::string,std::string> installed;
};
Source softwareSource(AppState *state);
void inspect(const Source &input,Catalog &catalog,const AvailableUpdates &offers,
              const std::atomic<bool> &cancel,const update_preview::Progress &progress);
Model discover(const Source &input,Catalog &catalog,const std::atomic<bool> &cancel,
               const update_preview::Progress &progress);
}
}

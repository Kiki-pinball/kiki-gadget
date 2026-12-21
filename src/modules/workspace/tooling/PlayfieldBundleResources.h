#pragma once

#include "LayoutEditorServer.h"
#include "PlayfieldBundleStore.h"

// The per-model diagnostic bundles and editor page are embedded so Gadget
// hosts the editor without a checkout. Optional topper photos are supplied
// by the application provider from the installed artwork cache.
namespace kiki::native::playfield_bundles {

// A bundle provider reading the resources embedded in the running module.
const Provider &embeddedProvider();

// Embedded metadata with cached drawings and optional topper photos.
const Provider &applicationProvider();

// Run only for a request from the playfield viewer. Empty means success.
std::string prepareDrawing(const std::string &model, const std::atomic<bool> &running);

}  // namespace kiki::native::playfield_bundles

namespace kiki::native::layout_editor_server {

// Serves the editor page assets embedded in the running module.
AssetResolver embeddedAssets();

}  // namespace kiki::native::layout_editor_server

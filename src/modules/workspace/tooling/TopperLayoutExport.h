#pragma once

#include "PlayfieldBundleStore.h"

#include <string>
#include <string_view>

// Exports the VPX plugin's LED-topper handoff from a model's playfield
// bundle: the topper overlay's artwork plus every topper LED's normalized
// position, keyed by the factory-manual numbers the plugin samples. RGB
// packages appear in the bundle as three channel lamps (name stem plus
// -R/-G/-B, kinds RGB_R/RGB_G/RGB_B); they are folded into one entry at
// their centroid so a strip renders as its packages, not as channel dots.
namespace kiki::native::topper_export {

struct ExportedTopper {
    std::wstring layoutPath;
    std::wstring artworkPath;
    int entryCount = 0;
};

/* Writes the layout and all referenced presentation images into outputDirectory
 * (created as needed) for profileId's model, read from the bundle provider.
 * Returns false with an empty error when there is no presentation or diagnostic
 * topper overlay, and false with a message on a real failure. */
bool exportTopperHandoff(const playfield_bundles::Provider &provider,
                         std::wstring_view profileId,
                         const std::wstring &outputDirectory,
                         ExportedTopper *exported,
                         std::wstring *error);

/* Availability probe for a presentation or diagnostic topper overlay, without
 * writing files. A present-but-broken presentation reports its error at export. */
bool topperOverlayAvailable(const playfield_bundles::Provider &provider,
                            std::wstring_view profileId);

}  // namespace kiki::native::topper_export

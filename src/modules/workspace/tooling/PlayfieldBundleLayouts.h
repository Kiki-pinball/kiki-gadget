#pragma once

#include "PlayfieldBundleStore.h"
#include "modules/game_library/playfield/PlayfieldLayout.h"
#include "modules/runtime/launch/ProfileInventory.h"

#include <optional>
#include <string>
#include <string_view>

/* The per-model playfield bundles as the Lights, Switches, Mechanisms and
 * LED replay views consume them: the model a running profile names, its
 * layout re-keyed to manual ids, and its playfield artwork. A model with a
 * bundle but no service-menu artwork of its own (a Spike 1 title, whose
 * drawing was supplied by hand) still gets a picture this way. */
namespace kiki::native::playfield_bundles {

// Resolve the same developer bundle directory for the editor and all viewers.
std::wstring developerBundleRoot(const std::wstring &configuredRoot,
                                 const std::wstring &applicationDirectory);

// The bundle model a profile id names: "GHOSTBUSTERS_LE/1.17.0" ->
// "GHOSTBUSTERS_LE". An inspected model without a version works as well.
std::string modelForProfile(std::wstring_view profileId);

// An unprofiled release can still name a known game's directory. Collapse
// versions of that model, never two distinct editions sharing an alias.
std::string modelForGame(std::wstring_view identity, std::wstring_view platform,
                         const rom_launch::ProfileInventory &catalog);

/* Loads the model's layout.json for `profileId`, re-keyed to manual ids
 * through inventory.json. `profile` receives the profile id the bundle was
 * synced from and the platform comes from source.json.
 * A Spike 1 bundle is authored by hand, and its
 * positions must not be replaced by a service-menu read of the game
 * binary. Returns false without an error when the provider has no bundle
 * for the model, and false with an error when the bundle is unreadable. */
bool loadLayoutForProfile(const Provider &provider, std::wstring_view profileId,
                          game_library::playfield::Layout *layout,
                          std::wstring *profile, std::wstring *error,
                          std::string *platform = nullptr);

// The bundle's artwork for the layout's first overlay, the playfield, when
// the bundle carries it.
std::optional<std::string> playfieldArtworkForProfile(
    const Provider &provider, std::wstring_view profileId);
// The bundle's artwork for one overlay of the layout, by its index in the
// layout's overlay order, when the bundle carries it.
std::optional<std::string> overlayArtworkForProfile(
    const Provider &provider, std::wstring_view profileId, int overlayIndex);

}  // namespace kiki::native::playfield_bundles

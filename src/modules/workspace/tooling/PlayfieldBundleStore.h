#pragma once

#include <optional>
#include <memory>
#include <string>
#include <vector>

// The native equivalent of the Python layout editor's bundle store. It reads
// the per-model playfield bundles (layout.json, inventory.json, source.json,
// artwork) and produces exactly the JSON payloads the browser editor page
// already expects, so the same page runs unchanged against a Gadget-hosted
// server. Saving rewrites layout.json byte-compatibly with Kiki's format so a
// developer can copy it straight back into the Kiki checkout.
namespace kiki::native::playfield_bundles {

// Supplies bundle files by model and relative path from directories,
// embedded resources, or installed optional artwork.
class Provider {
public:
    virtual ~Provider() = default;
    // The game-model ids that have a bundle, e.g. "DEADPOOL_PRO".
    virtual std::vector<std::string> models() const = 0;
    // A picker hint only. Never open a library of archives to build a menu.
    virtual bool hasFirmware(const std::string &) const { return false; }
    // Read one file within a model, e.g. "layout.json" or
    // "artwork/assets/nuk/images/test/x.png". Returns false when absent.
    virtual bool read(const std::string &model, const std::string &relative,
                      std::string *bytes) const = 0;
    // An explicit recovery request bypasses a broken local override without
    // deleting or replacing the user's file.
    virtual bool readDrawing(const std::string &model, const std::string &relative,
                             std::string *bytes) const { return read(model, relative, bytes); }
    // Ordinary layouts only need the PNG signature and dimensions for the
    // picker. Keep providers that authenticate downloaded bytes on read().
    virtual bool artworkHeader(const std::string &model, const std::string &relative,
                               std::string *header) const {
        return read(model, relative, header);
    }
};

// A bundle provider backed by a directory (the checkout's
// src/app/resources/playfields).
class DirectoryProvider : public Provider {
public:
    explicit DirectoryProvider(std::wstring root) : root_(std::move(root)) {}
    std::vector<std::string> models() const override;
    bool read(const std::string &model, const std::string &relative,
              std::string *bytes) const override;
    bool artworkHeader(const std::string &model, const std::string &relative,
                       std::string *header) const override;
    const std::wstring &root() const { return root_; }

private:
    std::wstring root_;
};

// Reads a per-user override directory first and falls back to a base
// provider. A downloaded Gadget serves the embedded bundles through this, so
// a viewer's saved layout takes priority over the application provider.
class OverlayProvider : public Provider {
public:
    OverlayProvider(const Provider *base, std::wstring overrideRoot)
        : base_(base), overrideRoot_(std::move(overrideRoot)) {}
    OverlayProvider(std::unique_ptr<Provider> base, std::wstring overrideRoot)
        : ownedBase_(std::move(base)), base_(ownedBase_.get()), overrideRoot_(std::move(overrideRoot)) {}
    std::vector<std::string> models() const override;
    bool read(const std::string &model, const std::string &relative,
              std::string *bytes) const override;
    bool artworkHeader(const std::string &model, const std::string &relative,
                       std::string *header) const override;
    const std::wstring &overrideRoot() const { return overrideRoot_; }
    bool readDrawing(const std::string &model, const std::string &relative,
                     std::string *bytes) const override {
        return base_->readDrawing(model, relative, bytes);
    }

private:
    std::unique_ptr<Provider> ownedBase_;
    const Provider *base_;
    std::wstring overrideRoot_;
};

struct SaveResult {
    bool ok = false;
    bool changed = false;
    std::wstring writtenPath;   // the file that changed, for the report
    std::string error;          // set when ok is false
};

class Store {
public:
    // `provider` supplies the read-only bundle contents. When `writeRoot` is
    // non-empty a save writes <writeRoot>/<model>/layout.json (the developer
    // checkout, so the file matches what is copied into Kiki); otherwise the
    // store is read-only and saving is refused.
    Store(const Provider *provider, std::wstring writeRoot, std::wstring localBundleRoot = {})
        : provider_(provider), writeRoot_(std::move(writeRoot)), localBundleRoot_(std::move(localBundleRoot)) {}

    bool readOnly() const { return writeRoot_.empty(); }

    // GET /api/session
    std::string sessionJson() const;
    // GET /api/bundle?game=MODEL ; empty optional when the model is unknown.
    std::optional<std::string> bundleJson(const std::string &model) const;
    // GET /api/artwork?game=MODEL&overlay=N ; the PNG bytes, or empty.
    std::optional<std::string> artworkBytes(const std::string &model,
                                            int overlayIndex, bool manualOnly = false) const;
    // POST /api/save body. Returns the machine result; the caller renders it.
    SaveResult save(const std::string &model, const std::string &requestBody);

private:
    const Provider *provider_;
    std::wstring writeRoot_;
    // Full user-owned bundles must remain local even in checkout editing mode.
    std::wstring localBundleRoot_;
    std::wstring writeRootFor(const std::string &model) const;
};

}  // namespace kiki::native::playfield_bundles

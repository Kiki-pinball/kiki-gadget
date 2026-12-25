#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <map>
#include <vector>
#include <atomic>
#include <string>
#include <thread>

#include "PlayfieldBundleStore.h"

// A loopback HTTP server that hosts the browser layout editor from inside the
// Gadget. It binds 127.0.0.1 only, serves the embedded editor page and the
// playfield bundle JSON the page expects, and writes saves through the store.
// The server runs natively. Only the drawing generator uses bundled Python.
namespace kiki::native::layout_editor_server {

// Resolves an editor page asset (e.g. "editor.html", "static/editor.js") to
// its bytes and MIME type. Returns false when the asset does not exist.
using AssetResolver = std::function<bool(const std::string &path,
                                         std::string *bytes,
                                         std::string *contentType)>;

class Server {
public:
    using DrawingRequest = std::function<std::string(const std::string &, const std::atomic<bool> &)>;
    Server(playfield_bundles::Store *store, AssetResolver assets, DrawingRequest drawing = {})
        : store_(store), assets_(std::move(assets)), drawing_(std::move(drawing)) {}
    ~Server();

    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    // Binds 127.0.0.1 on preferredPort, or any free port if that is taken.
    // Returns false and sets error on failure.
    bool start(int preferredPort, std::wstring *error);
    void stop();
    // Live diagnostics can start first. The host owns the store until the server stops.
    void attachStore(playfield_bundles::Store *store) { store_ = store; }
    // The actual bound port, valid after a successful start.
    int port() const { return port_; }
    bool running() const { return running_; }
    // UI-thread producers publish immutable snapshots; HTTP never touches a runtime.
    void resetView(const std::string &window);
    void publishViewState(std::string state, const std::string &window = "");
    bool viewRequested(const std::string &window = "") const;
    std::vector<std::string> takeViewActions(const std::string &window = "");

private:
    struct Connection;
    void acceptLoop();
    void serve(unsigned long long connection);

    std::atomic<playfield_bundles::Store *> store_;
    AssetResolver assets_;
    DrawingRequest drawing_;
    std::mutex drawingMutex_;
    std::atomic<unsigned long long> listen_{~0ull}; // SOCKET, kept opaque in the header
    int port_ = 0;
    std::atomic<bool> running_{false};
    mutable std::mutex viewMutex_;
    struct ViewChannel {
        std::string state = "{\"status\":\"Waiting for Gadget\"}";
        std::vector<std::string> actions;
        unsigned long long requestedAt = 0;
    };
    std::map<std::string, ViewChannel> views_;
    bool winsock_ = false;
    std::thread accept_;
    std::vector<std::shared_ptr<Connection>> connections_;
};

}  // namespace kiki::native::layout_editor_server

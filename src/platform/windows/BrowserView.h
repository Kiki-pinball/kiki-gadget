#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <windows.h>

namespace kiki::native::browser_view {

// Only the loopback server selected by Gadget may navigate this hosted view.
inline std::wstring localOrigin(std::wstring_view url) {
    constexpr std::wstring_view prefix = L"http://127.0.0.1:";
    if (url.substr(0, prefix.size()) != prefix)
        return {};
    const auto end = url.find(L'/', prefix.size());
    if (end == url.npos || end == prefix.size())
        return {};
    unsigned port = 0;
    for (auto c : url.substr(prefix.size(), end - prefix.size())) {
        if (c < L'0' || c > L'9' || port > 6553)
            return {};
        port = port * 10 + (c - L'0');
    }
    return port > 0 && port <= 65535 ? std::wstring(url.substr(0, end + 1)) : L"";
}

// NavigateToString can surface its HTML as an internal data URL. Match its bytes.
bool documentAddress(std::wstring_view uri, const std::wstring &html);

class View {
  public:
    using Status = std::function<void(const std::wstring &)>;
    using ExternalLink = std::function<void(const std::wstring &)>;
    struct ImageSelection {
        std::wstring source, fallback;
        bool previewOnly = false;
        bool pending = false;
    };
    using ImageSelected = std::function<void(const ImageSelection &)>;
    View();
    ~View();
    View(const View &) = delete;
    View &operator=(const View &) = delete;
    // Called on Gadget's STA thread. Completion is asynchronous and lifetime-safe.
    void open(HWND parent, const std::wstring &dataRoot, const std::wstring &url, Status status,
              bool preserveView = false);
    // Remote image search uses a separate browser profile and has no local tool access.
    void openImageSearch(HWND parent, const std::wstring &dataRoot, const std::wstring &url,
                         Status status, ImageSelected imageSelected);
    // Bundled read-only documents never navigate away. User-initiated links
    // may be handed to the caller for opening in the system browser.
    void openDocument(HWND parent, const std::wstring &dataRoot, const std::wstring &html, Status status, ExternalLink externalLink = {});
    // Trusted bundled tools only; callbacks never run for remote documents.
    using DocumentMessage = std::function<void(const std::string &)>;
    void openToolDocument(HWND parent, const std::wstring &dataRoot, const std::wstring &html,
                          Status status, DocumentMessage message);
    void postToolMessage(const std::string &json);
    // Bounds are physical client pixels. Supplying DPI keeps a document's CSS
    // scale aligned with its native frame; zero retains automatic monitor scale.
    void resize(const RECT &bounds, UINT dpi = 0);
    void visible(bool show);
    void focus();
    void moved();
    void confirmClose(std::function<void(bool)> completed);
    void close();

  private:
    void openImpl(HWND parent, const std::wstring &dataRoot, const std::wstring &url,
                  Status status, bool preserveView, ImageSelected imageSelected, const std::wstring &document = {}, ExternalLink externalLink = {},
                  DocumentMessage documentMessage = {});
    struct State;
    std::shared_ptr<State> state_;
};

} // namespace kiki::native::browser_view

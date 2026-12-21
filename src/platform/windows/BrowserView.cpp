#define NOMINMAX
#include "platform/windows/dialogs/Notice.h"
#include "BrowserView.h"
#include <wincrypt.h>
#include "core/Json.h"
#include "PortableEnvironment.h"
#include <atomic>
#include <array>
#include <deque>
#include <map>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

// Keep the generated Microsoft SDK isolated from application headers.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#include "third_party/webview2/WebView2.h"
#pragma GCC diagnostic pop

namespace kiki::native::browser_view {
namespace {
template <class Interface, const IID *Id, class... Args> class Callback final : public Interface {
    std::atomic<ULONG> references_{1};
    std::function<HRESULT(Args...)> action_;

  public:
    explicit Callback(std::function<HRESULT(Args...)> action) : action_(std::move(action)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != *Id)
            return E_NOINTERFACE;
        *out = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto remaining = --references_;
        if (!remaining)
            delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override { return action_(args...); }
};
using EnvironmentReady = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
                                  &IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
                                  HRESULT, ICoreWebView2Environment *>;
using ControllerReady = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                                 &IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                                 HRESULT, ICoreWebView2Controller *>;
using NavigationStarting = Callback<ICoreWebView2NavigationStartingEventHandler,
                                    &IID_ICoreWebView2NavigationStartingEventHandler,
                                    ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>;
using NavigationCompleted = Callback<ICoreWebView2NavigationCompletedEventHandler,
                                     &IID_ICoreWebView2NavigationCompletedEventHandler,
                                     ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *>;
using NewWindow = Callback<ICoreWebView2NewWindowRequestedEventHandler,
                           &IID_ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *,
                           ICoreWebView2NewWindowRequestedEventArgs *>;
using ProcessFailed =
    Callback<ICoreWebView2ProcessFailedEventHandler, &IID_ICoreWebView2ProcessFailedEventHandler,
             ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *>;
using ImageResponse = Callback<ICoreWebView2WebResourceResponseReceivedEventHandler,
    &IID_ICoreWebView2WebResourceResponseReceivedEventHandler,
    ICoreWebView2 *, ICoreWebView2WebResourceResponseReceivedEventArgs *>;
using ImageContent = Callback<ICoreWebView2WebResourceResponseViewGetContentCompletedHandler,
    &IID_ICoreWebView2WebResourceResponseViewGetContentCompletedHandler, HRESULT, IStream *>;

std::wstring imageData(IStream *stream) {
    if (!stream) return {};
    constexpr size_t limit = 32 * 1024 * 1024;
    std::vector<unsigned char> bytes;
    std::array<unsigned char, 65536> chunk{};
    for (;;) {
        ULONG count = 0;
        if (FAILED(stream->Read(chunk.data(), static_cast<ULONG>(chunk.size()), &count)) ||
            bytes.size() + count > limit) return {};
        if (!count) break;
        bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + count);
    }
    if (bytes.empty()) return {};
    // The consumer sniffs actual bytes with WIC; the data-URI media type is
    // just transport framing, not a promise that a selected JPEG is PNG.
    std::wstring result = L"data:image/png;base64,";
    constexpr wchar_t alphabet[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    result.reserve(result.size() + ((bytes.size() + 2) / 3) * 4);
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const unsigned value = (bytes[i] << 16) |
            (i + 1 < bytes.size() ? bytes[i+1] << 8 : 0) |
            (i + 2 < bytes.size() ? bytes[i+2] : 0);
        result += alphabet[(value >> 18) & 63]; result += alphabet[(value >> 12) & 63];
        result += i + 1 < bytes.size() ? alphabet[(value >> 6) & 63] : L'=';
        result += i + 2 < bytes.size() ? alphabet[value & 63] : L'=';
    }
    return result;
}
using WebMessage = Callback<ICoreWebView2WebMessageReceivedEventHandler,
    &IID_ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *>;

bool imageSearchAddress(std::wstring_view url) {
    for (auto origin : {L"https://www.google.com/", L"https://consent.google.com/"})
        if (url.rfind(origin, 0) == 0) return true;
    return false;
}
constexpr wchar_t kSelectImageScript[] = LR"JS((() => {
    if (window !== top || window.__kikiImagePicker) return;
    window.__kikiImagePicker = true;
    let selection = 0;
    window.__kikiCancelImageSelection = () => { ++selection; };
    const src = img => img.currentSrc || img.src;
    const thumbnail = url => url.startsWith('data:') ||
        /^https:\/\/encrypted-tbn\d*\.gstatic\.com\//.test(url);
    const original = img => {
        // Google sometimes exposes the publisher's original in its image link.
        const link = img.closest('a[href]');
        if (link) {
            try {
                const url = new URL(link.href).searchParams.get('imgurl');
                if (url && url.startsWith('https://')) return url;
            } catch (_) {}
        }
        return src(img);
    };
    const mainPreview = () => {
        const images = [...document.querySelectorAll('[role="dialog"] img')];
        return images.filter(img => {
            const r = img.getBoundingClientRect();
            return r.width >= 100 && r.height >= 100 && r.top >= 0 && r.top < innerHeight;
        })[0];
    };
    document.addEventListener('click', event => {
        if (!event.isTrusted) return;
        const img = event.target.closest('img');
        if (!img || img.naturalWidth < 100 || img.naturalHeight < 80) return;
        const ticket = ++selection;
        const fallback = src(img);
        const previous = mainPreview();
        const previousSource = previous ? src(previous) : '';
        const started = performance.now();
        window.chrome.webview.postMessage(JSON.stringify({pending:true}));
        // Let Google open and load the selected result's larger image. Never
        // mistake an unchanged preview of the preceding result for this click.
        const resolve = () => {
            if (ticket !== selection) return;
            const preview = mainPreview();
            const changed = preview && (preview !== previous || src(preview) !== previousSource);
            const candidate = changed ? preview : img;
            const url = original(candidate);
            const loaded = candidate.complete && candidate.naturalWidth >= 100;
            if ((!loaded || thumbnail(url)) && performance.now() - started < 5000) {
                setTimeout(resolve, 150);
                return;
            }
            if (url.startsWith('https://') || /^data:image\/(png|jpeg|webp);base64,/.test(url)) {
                window.chrome.webview.postMessage(JSON.stringify({
                    source:url, fallback, previewOnly:thumbnail(url)
                }));
            }
        };
        setTimeout(resolve, 450);
    }, true);
    addEventListener('pagehide', () => { ++selection; });
})())JS";
using ScriptCompleted = Callback<ICoreWebView2ExecuteScriptCompletedHandler,
                                 &IID_ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>;

std::wstring failure(const wchar_t *message, HRESULT result) {
    wchar_t code[24]{};
    swprintf(code, 24, L" (0x%08lX)", static_cast<unsigned long>(result));
    return std::wstring(message) + code;
}

bool unpack(const std::filesystem::path &root, const wchar_t *resource, const wchar_t *name) {
    const auto module = GetModuleHandleW(nullptr);
    const auto found = FindResourceW(module, resource, MAKEINTRESOURCEW(10));
    const auto size = found ? SizeofResource(module, found) : 0;
    const auto bytes =
        found ? static_cast<const char *>(LockResource(LoadResource(module, found))) : nullptr;
    if (!bytes || !size)
        return false;
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error)
        return false;
    const auto path = root / name;
    std::ifstream existing(path, std::ios::binary | std::ios::ate);
    if (existing && existing.tellg() == static_cast<std::streamoff>(size)) {
        std::vector<char> contents(size);
        existing.seekg(0);
        if (existing.read(contents.data(), size) &&
            std::equal(contents.begin(), contents.end(), bytes))
            return true;
    }
    existing.close();
    const auto temporary = path.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream output(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    output.write(bytes, size);
    output.close();
    const bool ok = output && MoveFileExW(temporary.c_str(), path.c_str(),
                                          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok)
        DeleteFileW(temporary.c_str());
    return ok;
}

using CreateEnvironment =
    HRESULT(STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *,
                              ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
CreateEnvironment loader(const std::wstring &dataRoot) {
    // A loader is process-lifetime: WebView2 can still deliver an asynchronous
    // completion after a window has closed. Never unload its code underneath it.
    static HMODULE module = nullptr;
    if (!module) {
        const auto root = std::filesystem::path(dataRoot) / L"browser" / L"sdk-1.0.4191.47";
        if (!unpack(root, L"KIKI_WEBVIEW2_LICENSE", L"LICENSE.txt") ||
            !unpack(root, L"KIKI_WEBVIEW2_NOTICE", L"NOTICE.txt") ||
            !unpack(root, L"KIKI_WEBVIEW2_LOADER", L"WebView2Loader.dll"))
            return nullptr;
        module = LoadLibraryExW((root / L"WebView2Loader.dll").c_str(), nullptr,
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    return module ? reinterpret_cast<CreateEnvironment>(reinterpret_cast<void *>(
                        GetProcAddress(module, "CreateCoreWebView2EnvironmentWithOptions")))
                  : nullptr;
}
} // namespace

bool documentAddress(std::wstring_view uri, const std::wstring &html) {
    if (uri == L"about:blank") return true;
    constexpr std::wstring_view prefix = L"data:text/html;charset=utf-8;base64,";
    if (uri.substr(0,prefix.size()) != prefix) return false;
    const auto encoded = uri.substr(prefix.size());
    const auto expected = utf8(html);
    DWORD size = 0;
    if (!CryptStringToBinaryW(encoded.data(),static_cast<DWORD>(encoded.size()),CRYPT_STRING_BASE64,nullptr,&size,nullptr,nullptr) || size != expected.size()) return false;
    std::string decoded(size,'\0');
    return CryptStringToBinaryW(encoded.data(),static_cast<DWORD>(encoded.size()),CRYPT_STRING_BASE64,reinterpret_cast<BYTE *>(decoded.data()),&size,nullptr,nullptr) && decoded == expected;
}

struct View::State : std::enable_shared_from_this<View::State> {
    HWND parent = nullptr;
    RECT bounds{};
    bool show = true;
    UINT dpi = 0;
    UINT64 documentNavigation = 0;
    std::wstring navigatingDocument;
    std::wstring url, origin, document;
    Status status;
    ExternalLink externalLink;
    DocumentMessage documentMessage;
    ImageSelected imageSelected;
    std::map<std::wstring, std::shared_ptr<ICoreWebView2WebResourceResponseView>> imageResponses;
    std::deque<std::wstring> imageOrder;
    unsigned long long imageSequence = 0;
    void resolveImage(const std::wstring &url, unsigned long long sequence, Status completed) {
        const auto found = imageResponses.find(url);
        if (found == imageResponses.end()) { completed(url); return; }
        const auto response = found->second;
        const auto weak = weak_from_this();
        auto *ready = new ImageContent([weak, sequence, response, url, completed](HRESULT code, IStream *stream) {
            const auto state = weak.lock();
            if (!state || !state->parent || !state->imageSelected || sequence != state->imageSequence) return S_OK;
            std::wstring data;
            try { if (SUCCEEDED(code)) data = imageData(stream); } catch (...) {}
            completed(data.empty() ? url : data);
            return S_OK;
        });
        const auto result = response->GetContent(ready);
        ready->Release();
        if (FAILED(result) && imageSelected) completed(url);
    }
    void selectImage(ImageSelection selection) {
        const auto sequence = ++imageSequence;
        if (selection.pending) { imageSelected(selection); return; }
        const auto weak = weak_from_this();
        resolveImage(selection.source, sequence, [weak, sequence, selection](const std::wstring &source) mutable {
            const auto state = weak.lock();
            if (!state || !state->parent || sequence != state->imageSequence) return;
            if (selection.source == selection.fallback) selection.fallback.clear();
            selection.source = source;
            state->resolveImage(selection.fallback, sequence, [weak, sequence, selection](const std::wstring &fallback) mutable {
                const auto current = weak.lock();
                if (!current || !current->parent || !current->imageSelected || sequence != current->imageSequence) return;
                selection.fallback = fallback;
                current->imageSelected(selection);
            });
        });
    }
    ICoreWebView2Controller *controller = nullptr;
    ICoreWebView2 *web = nullptr;
    void resize() {
        if (!controller) return;
        ICoreWebView2Controller3 *sizing = nullptr;
        if (SUCCEEDED(controller->QueryInterface(IID_ICoreWebView2Controller3,reinterpret_cast<void **>(&sizing)))) {
            // Native control rectangles are already scaled. Do not scale their
            // bounds again; only change the CSS pixel density inside the view.
            sizing->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
            sizing->put_ShouldDetectMonitorScaleChanges(dpi == 0);
            if (dpi) sizing->put_RasterizationScale(static_cast<double>(dpi) / USER_DEFAULT_SCREEN_DPI);
            sizing->Release();
        }
        controller->put_Bounds(bounds);
    }
    void report(const std::wstring &text) {
        if (parent && status)
            status(text);
    }
    void stop() {
        parent = nullptr;
        status = {};
        externalLink = {};
        imageSelected = {};
        imageResponses.clear(); imageOrder.clear(); ++imageSequence;
        if (controller)
            controller->Close();
        if (web) {
            web->Release();
            web = nullptr;
        }
        if (controller) {
            controller->Release();
            controller = nullptr;
        }
    }
    ~State() { stop(); }
};

View::View() = default;
View::~View() { close(); }
void View::close() {
    if (state_)
        state_->stop();
    state_.reset();
}

void View::open(HWND parent, const std::wstring &dataRoot, const std::wstring &url, Status status,
                bool preserveView) {
    openImpl(parent, dataRoot, url, std::move(status), preserveView, {});
}
void View::openImageSearch(HWND parent, const std::wstring &dataRoot, const std::wstring &url,
                           Status status, ImageSelected imageSelected) {
    openImpl(parent, dataRoot, url, std::move(status), false, std::move(imageSelected));
}
void View::openDocument(HWND parent, const std::wstring &dataRoot, const std::wstring &html, Status status, ExternalLink externalLink) {
    if (state_ && state_->documentMessage) close();
    openImpl(parent, dataRoot, L"about:blank", std::move(status), false, {}, html, std::move(externalLink));
}
void View::openToolDocument(HWND parent, const std::wstring &dataRoot, const std::wstring &html,
                            Status status, DocumentMessage message) {
    close();
    openImpl(parent, dataRoot, L"about:blank", std::move(status), false, {}, html, {}, std::move(message));
}
void View::postToolMessage(const std::string &json) {
    if (state_ && state_->web && state_->documentMessage)
        state_->web->PostWebMessageAsJson(wide(json).c_str());
}
void View::openImpl(HWND parent, const std::wstring &dataRoot, const std::wstring &url, Status status,
                    bool preserveView, ImageSelected imageSelected, const std::wstring &document, ExternalLink externalLink,
                    DocumentMessage documentMessage) {
    const auto origin = !document.empty() ? L"bundled-document"
        : imageSelected && imageSearchAddress(url) ? L"image-search" : localOrigin(url);
    if (origin.empty() || (imageSelected && !imageSearchAddress(url))) {
        status(L"The tool address is not a Gadget loopback address.");
        return;
    }
    if (state_ && state_->parent == parent && state_->origin == origin) {
        state_->status = std::move(status);
        state_->externalLink = std::move(externalLink);
        state_->imageSelected = std::move(imageSelected);
        ++state_->imageSequence;
        if (state_->imageSelected && state_->web)
            state_->web->ExecuteScript(L"window.__kikiCancelImageSelection?.()", nullptr);
        if (!document.empty()) {
            if (state_->document != document) {
                state_->document = document;
                state_->report(L"Loading document...");
                if (state_->web && FAILED(state_->web->NavigateToString(document.c_str())))
                    state_->report(L"The document could not load. Use View source to read it.");
            }
            return;
        }
        if (preserveView)
            return;
        std::wstring currentUrl = state_->url;
        if (state_->web) {
            LPWSTR source = nullptr;
            if (SUCCEEDED(state_->web->get_Source(&source)) && source)
                currentUrl = source;
            CoTaskMemFree(source);
        }
        // The panel changes history in-place when its selected view changes.
        if (currentUrl != url && state_->web) {
            state_->imageResponses.clear(); state_->imageOrder.clear();
            state_->report(L"Loading browser...");
            const auto result = state_->web->Navigate(url.c_str());
            if (FAILED(result))
                state_->report(failure(
                    L"The tool page could not load. Close and reopen it to try again.", result));
        }
        state_->url = url;
        return;
    }
    close();
    state_ = std::make_shared<State>();
    auto state = state_;
    state->parent = parent;
    state->url = url;
    state->origin = origin;
    state->document = document;
    state->documentMessage = std::move(documentMessage);
    state->status = std::move(status);
    state->externalLink = std::move(externalLink);
    state->imageSelected = std::move(imageSelected);
    state->report(L"Loading browser...");
    const auto create = loader(dataRoot);
    if (!create) {
        state->report(
            L"Gadget could not prepare its browser loader. Close and reopen this window "
            L"to try again.");
        return;
    }
    auto *ready = new EnvironmentReady([state](HRESULT result,
                                               ICoreWebView2Environment *environment) {
        if (!state->parent)
            return S_OK;
        if (FAILED(result) || !environment) {
            state->report(
                failure(L"This window needs Microsoft Edge WebView2 Runtime. Install or "
                        L"repair it, then close and reopen this window.",
                        result));
            return S_OK;
        }
        auto *controllerReady = new ControllerReady([state](HRESULT result,
                                                            ICoreWebView2Controller *controller) {
            if (!state->parent) {
                if (controller)
                    controller->Close();
                return S_OK;
            }
            if (FAILED(result) || !controller) {
                state->report(failure(L"The browser window could not start. Close and reopen this window to try again.",
                                      result));
                return S_OK;
            }
            state->controller = controller;
            controller->AddRef();
            result = controller->get_CoreWebView2(&state->web);
            if (FAILED(result) || !state->web) {
                state->report(failure(L"The browser view could not start. Close and reopen this window to try again.",
                                      result));
                return S_OK;
            }
            state->resize();
            controller->put_IsVisible(state->show);
            ICoreWebView2Settings *settings = nullptr;
            if (SUCCEEDED(state->web->get_Settings(&settings))) {
                settings->put_IsStatusBarEnabled(FALSE);
                settings->put_AreDefaultContextMenusEnabled(FALSE);
                settings->put_AreDevToolsEnabled(FALSE);
                settings->Release();
            }
            const std::weak_ptr<State> weak = state;
            const auto registered = [&](HRESULT value) {
                if (SUCCEEDED(value))
                    return true;
                state->report(failure(L"The browser could not finish starting. Close and reopen this window to try again.",
                                      value));
                return false;
            };
            EventRegistrationToken token{};
            auto *starting = new NavigationStarting(
                [weak](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) {
                    auto current = weak.lock();
                    LPWSTR uri = nullptr;
                    args->get_Uri(&uri);
                    const bool allowed = current && uri &&
                        (!current->document.empty() ? documentAddress(uri, current->document)
                         : current->imageSelected ? imageSearchAddress(uri)
                         : localOrigin(uri) == current->origin);
                    CoTaskMemFree(uri);
                    if (!allowed)
                        args->put_Cancel(TRUE);
                    else if (!current->document.empty()) {
                        args->get_NavigationId(&current->documentNavigation);
                        current->navigatingDocument = current->document;
                    }
                    return S_OK;
                });
            result = state->web->add_NavigationStarting(starting, &token);
            starting->Release();
            if (!registered(result))
                return S_OK;
            auto *complete = new NavigationCompleted(
                [weak](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) {
                    if (const auto current = weak.lock()) {
                        if (!current->document.empty()) {
                            UINT64 navigation = 0; args->get_NavigationId(&navigation);
                            // A cancelled or superseded load must not reveal a
                            // different topic, or replace its status with failure.
                            if (navigation != current->documentNavigation || current->navigatingDocument != current->document)
                                return S_OK;
                        }
                        BOOL ok = FALSE;
                        args->get_IsSuccess(&ok);
                        if (ok && current->imageSelected && current->web)
                            current->web->ExecuteScript(kSelectImageScript, nullptr);
                        COREWEBVIEW2_WEB_ERROR_STATUS error = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                        args->get_WebErrorStatus(&error);
                        current->report(ok ? L"" : !current->document.empty()
                            ? L"Document load failed (" + std::to_wstring(static_cast<int>(error)) + L"). Use View source to read it."
                            : L"The tool page could not load. Close and reopen Playfield Tools to try again.");
                    }
                    return S_OK;
                });
            result = state->web->add_NavigationCompleted(complete, &token);
            complete->Release();
            if (!registered(result))
                return S_OK;
            auto *popup =
                new NewWindow([weak](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) {
                    args->put_Handled(TRUE);
                    const auto current = weak.lock();
                    BOOL userInitiated=FALSE; args->get_IsUserInitiated(&userInitiated);
                    if (current && !current->document.empty() && current->externalLink && userInitiated) {
                        LPWSTR uri=nullptr; args->get_Uri(&uri);
                        if (uri) current->externalLink(uri);
                        CoTaskMemFree(uri);
                    }
                    return S_OK;
                });
            result = state->web->add_NewWindowRequested(popup, &token);
            popup->Release();
            if (!registered(result))
                return S_OK;
            if (state->imageSelected) {
                ICoreWebView2_2 *web2 = nullptr;
                if (SUCCEEDED(state->web->QueryInterface(IID_ICoreWebView2_2, reinterpret_cast<void **>(&web2)))) {
                    auto *received = new ImageResponse([weak](ICoreWebView2 *, ICoreWebView2WebResourceResponseReceivedEventArgs *args) {
                        const auto current = weak.lock();
                        if (!current || !current->parent) return S_OK;
                        ICoreWebView2WebResourceRequest *request = nullptr;
                        ICoreWebView2WebResourceResponseView *response = nullptr;
                        ICoreWebView2HttpResponseHeaders *headers = nullptr;
                        LPWSTR uri = nullptr, type = nullptr;
                        args->get_Request(&request); args->get_Response(&response);
                        if (request) { request->get_Uri(&uri); request->Release(); }
                        int code = 0;
                        if (response) { response->get_StatusCode(&code); response->get_Headers(&headers); }
                        if (headers) { headers->GetHeader(L"Content-Type", &type); headers->Release(); }
                        if (uri && type && code == 200 && wcsncmp(type, L"image/", 6) == 0) {
                            const std::wstring key(uri);
                            if (!current->imageResponses.count(key)) current->imageOrder.push_back(key);
                            current->imageResponses[key] = std::shared_ptr<ICoreWebView2WebResourceResponseView>(response,
                                [](auto *value) { value->Release(); });
                            response = nullptr;
                            while (current->imageOrder.size() > 256) {
                                current->imageResponses.erase(current->imageOrder.front()); current->imageOrder.pop_front();
                            }
                        }
                        if (response) response->Release();
                        CoTaskMemFree(uri); CoTaskMemFree(type); return S_OK;
                    });
                    result = web2->add_WebResourceResponseReceived(received, &token);
                    received->Release(); web2->Release();
                    if (!registered(result)) return S_OK;
                }
                auto *message = new WebMessage([weak](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) {
                    const auto current = weak.lock();
                    if (!current || !current->parent || !current->imageSelected) return S_OK;
                    LPWSTR source = nullptr, value = nullptr;
                    args->get_Source(&source);
                    if (source && imageSearchAddress(source) && SUCCEEDED(args->TryGetWebMessageAsString(&value)) && value) {
                        const std::wstring selected(value);
                        json::Value payload;
                        if (selected.size() <= 8 * 1024 * 1024 &&
                            json::parse(utf8(selected), &payload, nullptr, 8 * 1024 * 1024) && payload.isObject()) {
                            ImageSelection image;
                            if (const auto field = payload.find("pending")) image.pending = field->boolean();
                            if (const auto field = payload.find("source")) image.source = wide(field->string());
                            if (const auto field = payload.find("fallback")) image.fallback = wide(field->string());
                            if (const auto field = payload.find("previewOnly")) image.previewOnly = field->boolean();
                            const auto allowed = [](const std::wstring &url) {
                                return url.rfind(L"https://", 0) == 0 || url.rfind(L"data:image/", 0) == 0;
                            };
                            if (image.pending || (allowed(image.source) &&
                                (image.fallback.empty() || allowed(image.fallback)))) current->selectImage(std::move(image));
                        }
                    }
                    CoTaskMemFree(source); CoTaskMemFree(value); return S_OK;
                });
                result = state->web->add_WebMessageReceived(message, &token);
                message->Release();
                if (!registered(result)) return S_OK;
            }
            if (state->documentMessage) {
                auto *message = new WebMessage([weak](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) {
                    const auto current = weak.lock();
                    if (!current || !current->parent || !current->documentMessage) return S_OK;
                    LPWSTR source = nullptr, value = nullptr;
                    args->get_Source(&source);
                    if (source && documentAddress(source, current->document) &&
                        SUCCEEDED(args->TryGetWebMessageAsString(&value)) && value && wcslen(value) <= 65536)
                        current->documentMessage(utf8(value));
                    CoTaskMemFree(source); CoTaskMemFree(value);
                    return S_OK;
                });
                result = state->web->add_WebMessageReceived(message, &token);
                message->Release();
                if (!registered(result)) return S_OK;
            }
            auto *failed =
                new ProcessFailed([weak](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *) {
                    if (const auto current = weak.lock())
                        current->report(L"The browser stopped. Close and reopen this window to try again.");
                    return S_OK;
                });
            result = state->web->add_ProcessFailed(failed, &token);
            failed->Release();
            if (!registered(result))
                return S_OK;
            result = state->document.empty() ? state->web->Navigate(state->url.c_str()) : state->web->NavigateToString(state->document.c_str());
            if (FAILED(result))
                state->report(failure(
                    L"The tool page could not load. Close and reopen it to try again.", result));
            return S_OK;
        });
        const auto created =
            environment->CreateCoreWebView2Controller(state->parent, controllerReady);
        controllerReady->Release();
        if (FAILED(created))
            state->report(failure(L"The browser window could not start. Close and reopen this window to try again.",
                                  created));
        return S_OK;
    });
    const auto profileName = !state->document.empty() ? L"documents-profile"
        : state->imageSelected ? L"image-search-profile" : L"profile";
    const auto profile = (std::filesystem::path(dataRoot) / L"browser" / profileName).wstring();
    const auto result = create(nullptr, profile.c_str(), nullptr, ready);
    ready->Release();
    if (FAILED(result))
        state->report(failure(L"This window needs Microsoft Edge WebView2 Runtime. Install or "
                              L"repair it, then close and reopen this window.",
                              result));
}
void View::resize(const RECT &bounds, UINT dpi) {
    if (!state_)
        return;
    state_->bounds = bounds;
    state_->dpi = dpi;
    state_->resize();
}
void View::confirmClose(std::function<void(bool)> completed) {
    if (!state_ || !state_->web) {
        completed(true);
        return;
    }
    const std::weak_ptr<State> weak = state_;
    // Keep the page's existing beforeunload protection when its native host
    // closes. WebView2 Controller::Close itself does not dispatch this event.
    auto finish = [weak, completed](HRESULT result, LPCWSTR value) {
        const auto state = weak.lock();
        if (!state || !state->parent)
            return S_OK;
        if (FAILED(result) || !value || (wcscmp(value, L"true") && wcscmp(value, L"false"))) {
            const bool discard =
                kiki::native::notice::show(
                    state->parent,
                    L"The page could not check for unsaved changes. Close Playfield Tools anyway?",
                    L"Playfield Tools", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
            completed(discard);
        } else
            completed(wcscmp(value, L"true") == 0);
        return S_OK;
    };
    auto *callback = new ScriptCompleted(finish);
    const auto result = state_->web->ExecuteScript(
        LR"((() => { const event = new Event('beforeunload', {cancelable:true});
            window.dispatchEvent(event);
            return !event.defaultPrevented || window.confirm('Close Playfield Tools and discard unsaved layout changes?');
        })())",
        callback);
    callback->Release();
    if (FAILED(result))
        finish(result, nullptr);
}
void View::visible(bool show) {
    if (!state_)
        return;
    state_->show = show;
    if (state_->controller)
        state_->controller->put_IsVisible(show);
}
void View::focus() {
    if (state_ && state_->controller)
        state_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}
void View::moved() {
    if (state_ && state_->controller)
        state_->controller->NotifyParentWindowPositionChanged();
}
} // namespace kiki::native::browser_view

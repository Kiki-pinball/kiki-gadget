#pragma once
#include "DashboardKeys.h"
#include "DashboardTheme.h"
#include "core/AsyncSnapshot.h"
#include "platform/windows/BrowserView.h"
#include <deque>

namespace kiki::native::achievements::dashboard {

inline constexpr UINT dispatch=WM_APP+391, failed=WM_APP+392;
inline constexpr UINT_PTR assetTimer=7, startTimer=9;

// Optional enhancement over the existing offline native viewer. Keep the native
// controls usable until the bundled page actually acknowledges its host.
struct Panel {
    HWND window=nullptr, pane=nullptr;
    browser_view::View browser;
    bool attempted=false, ready=false, editing=false, initialized=false;
    uint64_t version=1;
    std::deque<std::string> inbox;
    std::deque<std::string> assets;
    kiki::AsyncSnapshot<std::vector<std::string>> work;
    Shortcuts keys;
    Snapshot snapshot;
    std::string lastState, lastData;
    std::string pairMessage, createdUuid, deferred;
    std::string ownerName, ownerInitials, ownerImage;
    uint64_t sequence=0;
    uint32_t queuedPair=0, afterMode=0;

    Palette palette;
    COLORREF shellTop=palette.background;
    std::string theme;

    void setPalette(const Palette &colors,COLORREF top) {
        palette=colors;
        shellTop=top;
        updateTheme();
    }
    void updateTheme(bool force=false) {
        if (!window) return;
        RECT area{},shell{};
        const auto parent=GetParent(window);
        GetClientRect(parent,&shell);
        GetClientRect(window,&area);
        MapWindowPoints(window,parent,reinterpret_cast<POINT *>(&area),2);
        auto css=themeStyle(palette,shellTop,area.top,area.bottom,shell.bottom);
        if (!force && css==theme) return;
        theme=std::move(css);
        if (ready) send({{"type",str("theme")},{"css",str(theme)}});
    }
    void start(HWND parent,const std::wstring &dataRoot) {
        if (attempted) return;
        attempted=true;
        window=parent;
        updateTheme();
        auto page=document(theme);
        if (page.empty()) return;
        pane=CreateWindowExW(WS_EX_CONTROLPARENT,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
                             0,0,1,1,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!pane) return;
        keys.emit=[this](Object value) { send(std::move(value)); };
        SetTimer(window,startTimer,12000,nullptr);
        browser.openToolDocument(pane,dataRoot,page,[this](const std::wstring &status) {
            if (!status.empty() && status!=L"Loading browser..." && status!=L"Loading document...")
                PostMessageW(window,failed,0,0);
        },[this](const std::string &data) {
            // A request can open a modal player editor. Leave WebView's
            // callback before dispatching to Gadget's ordinary message loop.
            if (data.size()>2048 || inbox.size()>=512) return;
            inbox.push_back(data);
            PostMessageW(window,dispatch,0,0);
        });
        layout();
    }
    void layout() {
        if (!pane) return;
        updateTheme();
        RECT area{};
        GetClientRect(window,&area);
        SetWindowPos(pane,HWND_TOP,0,0,std::max<LONG>(1,area.right),std::max<LONG>(1,area.bottom),SWP_NOACTIVATE);
        browser.resize(area,GetDpiForWindow(window));
        browser.moved();
    }
    void activate() {
        if (!pane) return;
        KillTimer(window,startTimer);
        ready=true;
        updateTheme(true); // The host may have resized or changed theme during startup.
        lastState.clear();
        lastData.clear();
        layout();
        ShowWindow(pane,SW_SHOWNA);
        browser.visible(IsWindowVisible(window)!=FALSE);
    }
    void visible(bool show) {
        if (!show) {
            editing=false;
            if (keys.listening()) error("Select the key box to resume capture.");
            keys.stop();
        }
        if (ready) browser.visible(show);
    }
    void shutdown() {
        keys.stop();
        keys.window=nullptr;
        work.stop();
        inbox.clear();
        deferred.clear();
        assets.clear();
        ready=false;
        editing=false;
        if (window) {
            KillTimer(window,startTimer);
            KillTimer(window,assetTimer);
        }
        browser.close();
        if (pane && IsWindow(pane)) DestroyWindow(pane);
        pane=nullptr;
        window=nullptr;
    }
    void post(const std::string &data) {
        if (ready && !data.empty()) browser.postToolMessage(data);
    }
    void send(Object value) { if (ready) post(encode(std::move(value))); }
    void feedback(std::string message,const char *kind="notice") {
        if (!message.empty()) send({{"type",str(kind)},{"text",str(std::move(message))}});
    }
    void error(const std::string &message) { feedback(message,"error"); }
    void invalidatePlayers() {
        ++version;
        keys.stop();
        editing=false;
        lastData.clear();
    }
    void publishData() {
        if (!ready || snapshot.data.empty()) return;
        snapshot.data["version"]=number(version);
        const auto data=json::encode(Value(snapshot.data),0);
        if (data!=lastData) {
            lastData=data;
            post(data);
        }
    }
    void resumeAction() {
        if (!ready || deferred.empty()) return;
        if (!IsWindowVisible(window)) {
            deferred.clear();
            error("Request cancelled when you left Insider Connected. Try again.");
            return;
        }
        inbox.push_back(std::exchange(deferred,{}));
        PostMessageW(window,dispatch,0,0);
    }
    void queue(const std::string &id) {
        if (!ready || id.empty() || id.size()>160 || assets.size()>=384) return;
        if (std::find(assets.begin(),assets.end(),id)!=assets.end()) return;
        if (assets.empty() && !work.busy()) SetTimer(window,assetTimer,25,nullptr);
        assets.push_back(id);
    }
    void serviceAssets(const Catalogs &catalogues, const Artwork &artwork, const Library &library,
                       const std::wstring &root) {
        try {
            if (auto messages=work.take()) for (const auto &message:*messages) post(message);
        } catch (...) { feedback("Some artwork could not be loaded."); }
        if (work.busy()) return;
        if (!catalogues || assets.empty() || !ready) {
            KillTimer(window,assetTimer);
            return;
        }
        std::vector<std::string> batch;
        while (!assets.empty() && batch.size()<10) {
            batch.push_back(std::move(assets.front()));
            assets.pop_front();
        }
        work.request([batch=std::move(batch),catalogues,artwork,library,root](const auto &cancel) {
            std::vector<std::string> result;
            for (const auto &id:batch) {
                if (cancel.load()) break;
                result.push_back(assetMessage(id,*catalogues,artwork,library,root));
            }
            return result;
        });
    }
    void resetImages() {
        work.cancel();
        assets.clear();
        send({{"type",str("resetImages")}});
    }
};

inline bool copyProfileLink(HWND window,const std::string &username) {
    if (username.empty() || username.size()>64 ||
        username.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")!=username.npos)
        return false;
    const auto link=L"https://ic.kiki-pinball.com/p/"+wide(username);
    const auto bytes=(link.size()+1)*sizeof(wchar_t);
    auto *block=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if (!block) return false;
    auto *data=GlobalLock(block);
    if (!data) { GlobalFree(block); return false; }
    std::memcpy(data,link.c_str(),bytes);
    GlobalUnlock(block);
    bool copied=false;
    if (OpenClipboard(window)) {
        copied=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,block);
        CloseClipboard();
    }
    if (!copied) GlobalFree(block);
    return copied;
}

} // namespace kiki::native::achievements::dashboard

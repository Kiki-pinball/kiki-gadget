#pragma once

#include "WorkspaceWindowsDetail.h"
#include "DndPhotoScene.h"
#include "modules/workspace/presentation/RomFramePainting.h"
#include "modules/launchpad/artwork/ArtworkAvailability.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"
#include "modules/runtime/launch/RomLaunch.h"
#include "modules/workspace/tooling/PlayfieldBundleResources.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include <future>
#include <sstream>

namespace kiki::native::workspace {

struct LiveTopper {
    struct Scene {
        std::unique_ptr<DndPhotoScene> chest;
        struct Frame {
            int width, height;
            std::vector<uint8_t> pixels;
        };
        std::unique_ptr<Frame> frame;
        std::wstring framePath;
        int x = 358, y = 110, width = 95, height = 146;
        unsigned rotation = 90;

        bool loadFrame(const std::filesystem::path &file, const std::wstring &rect,
                       const std::wstring &angle) {
            std::wistringstream in(rect);
            int left,top,w,h;
            wchar_t trailing;
            wchar_t comma1,comma2,comma3;
            if (!(in >> left >> comma1 >> top >> comma2 >> w >> comma3 >> h) ||
                comma1 != L',' || comma2 != L',' || comma3 != L',' || (in >> trailing) ||
                left < 0 || top < 0 || w <= 0 || h <= 0) return false;
            if (!companion_files::regularFile(file)) return false;
            Gdiplus::Bitmap source(file.c_str());
            const int fw = int(source.GetWidth()), fh = int(source.GetHeight());
            if (fw <= 0 || fh <= 0 || fw > 8192 || fh > 8192 || left > fw-w || top > fh-h)
                return false;
            // Flatten the static surround against black once, off the UI thread.
            auto cached = std::make_unique<Frame>();
            cached->width = fw;
            cached->height = fh;
            cached->pixels.resize(size_t(fw)*fh*4);
            {
                Gdiplus::Bitmap bitmap(fw,fh,fw*4,PixelFormat32bppPARGB,cached->pixels.data());
                Gdiplus::Graphics graphics(&bitmap);
                if (graphics.Clear(Gdiplus::Color(255,0,0,0)) != Gdiplus::Ok ||
                    graphics.DrawImage(&source,0,0,fw,fh) != Gdiplus::Ok) return false;
            }
            frame = std::move(cached);
            framePath = file.wstring();
            x=left; y=top; width=w; height=h;
            if (angle == L"0" || angle == L"90" || angle == L"180" || angle == L"270")
                rotation = unsigned(std::stoi(angle));
            return true;
        }
    };
    std::future<Scene> loading;
    Scene scene;
    bool dnd = false, announced = false;
    int pose = 0;
    std::array<std::uint8_t,1024> levels{};

    static Scene load(const std::filesystem::path &data, bool dnd, const std::wstring &table) {
        Scene out;
        if (!dnd) {
            namespace files = companion_files;
            for (const auto mode : {files::Mode::PerTable, files::Mode::Shared}) {
                const auto ini = files::namedPath(table, files::Kind::Ini, mode);
                if (!files::regularFile(ini)) continue;
                auto setting = [&](const wchar_t *key) {
                    return maintenance::readIniValue(ini.wstring(),L"Plugin.Kiki",key);
                };
                const auto name = setting(L"TopperImage");
                if (!name.empty() && out.loadFrame(ini.parent_path()/name, setting(L"TopperScreenRect"),
                                                     setting(L"TopperScreenRotation"))) return out;
            }
            out.loadFrame(data / L"assets/venom_topper/frame.png", L"358,110,95,146", L"90");
            return out;
        }
        if (!artwork::installed(data, artwork::dnd_topper)) return {};
        const auto dir = artwork::root(data, artwork::dnd_topper) / L"DUNGEONS_AND_DRAGONS_LE/topper-presentation";
        std::string bytes;
        if (!playfield_bundles::embeddedProvider().read("DUNGEONS_AND_DRAGONS_LE",
                "topper-presentation/topper-layout.json", &bytes)) return {};
        out.chest = std::make_unique<DndPhotoScene>();
        if (!out.chest->load(dir,bytes)) return {};
        return out;
    }

    bool ready() const { return scene.chest || scene.frame; }
    bool update(RuntimeHost *runtime, ULONGLONG now, bool visible) {
        bool loaded = false;
        if (loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try { scene = loading.get(); } catch (const std::exception &) { return true; }
            loaded = true;
        }
        if (!scene.chest) return loaded;
        runtime->copyLampLevels(levels);
        int endpoint=runtime->chestEndpoint();
        // Other revisions may expose real contacts. Never synthesize a motor on them.
        if (!DndTopperMotor::supported(runtime->profileId(), runtime->hasFittedTopper())) {
            const auto sample=runtime->observedDeviceStates();
            if (sample && sample->connected && sample->sessionId==runtime->sessionId() &&
                sample->profile==runtime->profileId() && sample->sampledAt+500>=now) {
                for (const auto &row : sample->devices.switches) {
                    if (!row.stateKnown || !row.active) continue;
                    const int id = row.manualId==L"T3" ? 0 : row.manualId==L"T1" ? 1 : row.manualId==L"T2" ? 2 : -1;
                    if (id<0) continue;
                    if (endpoint>=0 && endpoint!=id) { endpoint=-1; break; }
                    endpoint=id;
                }
            }
        }
        if (endpoint >= 0) pose = endpoint;
        return scene.chest->update(levels,pose,double(now),visible) || loaded;
    }

    bool paint(HDC dc, RECT bounds, RECT &display) {
        if (dnd) {
            display = {};
            return paintRomFrame(dc, bounds, scene.chest->pixels(), scene.chest->width(), scene.chest->height());
        }
        const auto &frame = *scene.frame;
        if (!paintRomFrame(dc, bounds, frame.pixels.data(), frame.width, frame.height)) return false;
        // Match the integer destination used by paintRomFrame for the live LCD.
        const double scale = std::min(double(bounds.right-bounds.left)/frame.width,
                                      double(bounds.bottom-bounds.top)/frame.height);
        const LONG w = LONG(frame.width*scale), h = LONG(frame.height*scale);
        const LONG x = bounds.left+(bounds.right-bounds.left-w)/2;
        const LONG y = bounds.top+(bounds.bottom-bounds.top-h)/2;
        display = {x+MulDiv(scene.x,w,frame.width), y+MulDiv(scene.y,h,frame.height),
                x+MulDiv(scene.x+scene.width,w,frame.width), y+MulDiv(scene.y+scene.height,h,frame.height)};
        return true;
    }
};
} // namespace kiki::native::workspace

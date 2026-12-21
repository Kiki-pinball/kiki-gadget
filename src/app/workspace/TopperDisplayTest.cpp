#include "TopperDisplay.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"
#include "modules/runtime/host/DndTopperMotor.h"
#include <iostream>
#include "DndPhotoScene.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <gdiplus.h>
#include <fstream>

using namespace kiki::native;
using namespace kiki::native::workspace;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed at " << __LINE__ << ": " #x "\n"; return 1; } } while (0)

// Tiny synthetic BMPs keep the test independent of player artwork and accounts.
static int checkRendering() {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path()/("kiki-topper-" + std::to_string(GetCurrentProcessId()));
    CHECK(fs::create_directory(dir));
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{dir};
    for (int i=0; i<3; ++i) {
        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(file) + sizeof(BITMAPINFOHEADER);
        file.bfSize = file.bfOffBits + 4;
        BITMAPINFOHEADER info{};
        info.biSize = sizeof(info);
        info.biWidth = info.biHeight = info.biPlanes = 1;
        info.biBitCount = 24;
        unsigned pixel = 0xffu << (8*i);
        std::ofstream bmp(dir/std::to_string(i),std::ios::binary);
        bmp.write(reinterpret_cast<char *>(&file),sizeof(file));
        bmp.write(reinterpret_cast<char *>(&info),sizeof(info));
        bmp.write(reinterpret_cast<char *>(&pixel),sizeof(pixel));
        CHECK(bmp);
    }
    DndPhotoScene scene;
    CHECK(scene.load(dir, R"({
        "image":"0","crop":[0,0,1,1],"width":256,"closedSwitch":"T3",
        "transitionMs":280,"lightDarkening":0.78,"letters":[],
        "lights":[{"rect":[0,0,0.25,0.25],"rgb":[10,11,12]}],
        "states":[{"switch":"T1","image":"1","source":[0,0,1,1],"destination":[0,0,1,1]},
                  {"switch":"T2","image":"2","source":[0,0,1,1],"destination":[0,0,1,1]}]
    })"));
    DndPhotoScene::Levels lamps{};
    auto awaitFrame = [&](int pose, double time) {
        const auto start = GetTickCount64();
        while (!scene.update(lamps,pose,time,true)) {
            if (GetTickCount64()-start > 3000) return false;
            Sleep(1);
        }
        return true;
    };
    auto center = [&] { return scene.pixels()+4*(128*256+128); };
    CHECK(awaitFrame(0,0));
    CHECK(center()[0]>240 && center()[1]==0);
    lamps[1] = 255;
    CHECK(!scene.update(lamps,1,10,true));
    CHECK(awaitFrame(1,150));
    CHECK(center()[0]>100 && center()[1]>100);
    CHECK(!scene.update(lamps,2,150,true));
    CHECK(awaitFrame(2,430));
    CHECK(center()[2]>240 && center()[0]==0);
    CHECK(!scene.update(lamps,0,500,false));
    lamps[12] = 255;
    CHECK(!scene.update(lamps,0,800,false));
    CHECK(awaitFrame(0,810));
    CHECK(center()[0]>240 && scene.pixels()[4*(32*256+32)]>150);
    CHECK(!scene.update(lamps,0,820,true));
    // Destroy with a render outstanding.
    lamps[12] = 0;
    scene.update(lamps,0,830,true);
    return 0;
}

namespace {
using namespace kiki::native::artwork;
constexpr auto dnd = L"DUNGEONS_AND_DRAGONS_LE/1.11.0";
static_assert(restoreDndPhotos(dnd, L"kiki", true, true, true));
static_assert(restoreDndPhotos(dnd, L"led", true, false, false));
static_assert(restoreDndPhotos(dnd, L"", true, false, false));
static_assert(!restoreDndPhotos(dnd, L"kiki", false, false, false));
static_assert(!restoreDndPhotos(dnd, L"off", true, false, false));
static_assert(!restoreDndPhotos(dnd, L"image", true, false, false));
static_assert(!restoreDndPhotos(dnd, L"video", true, false, false));
static_assert(!restoreDndPhotos(dnd, L"", true, true, false));
static_assert(!restoreDndPhotos(dnd, L"", true, false, true));
static_assert(!restoreDndPhotos(L"OTHER/1.11.0", L"kiki", true, false, false));
static_assert(venomTopper(L"VENOM_LE/1.0") && venomTopper(L"VENOM_PRO/1.0"));
}

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    CHECK(Gdiplus::GdiplusStartup(&token,&input,nullptr)==Gdiplus::Ok);
    int result = checkRendering();
    Gdiplus::GdiplusShutdown(token);
    CHECK(result==0);
    CHECK(topperAction(false,false,false)==DisplayAction::ShowTopper);
    CHECK(topperAction(true,false,false)==DisplayAction::HideTopper);
    CHECK(topperAction(true,true,false)==DisplayAction::ScreenOnly);
    CHECK(topperAction(true,true,true)==DisplayAction::HideScreen);
    CHECK(topperAction(false,true,true)==DisplayAction::ShowTopper);
    CHECK(!DndTopperMotor::supported(L"DUNGEONS_AND_DRAGONS_LE/1.10.0",true));
    CHECK(!DndTopperMotor::supported(L"DUNGEONS_AND_DRAGONS_LE/1.11.0",false));
    CHECK(DndTopperMotor::supported(L"DUNGEONS_AND_DRAGONS_LE/1.11.0",true));
    DndTopperMotor chest;
    auto tick = [&](int count) {
        while (count-- > 0) chest.advance(chest.last+10,false);
    };
    CHECK(chest.endpoint()==0);
    chest.demand = 100;
    tick(5);
    CHECK(chest.endpoint()==0);
    tick(1);
    CHECK(chest.endpoint()==-1 && chest.position==40);
    chest.advance(chest.last+1000,true);
    CHECK(chest.position==40);
    tick(24);
    CHECK(chest.endpoint()==1);
    chest.demand = -1;
    tick(25);
    CHECK(chest.endpoint()==0);
    tick(5);
    CHECK(chest.endpoint()==0);
    tick(25);
    CHECK(chest.endpoint()==2);
    chest.demand=0;
    tick(10);
    CHECK(chest.endpoint()==2);
    chest.demand=1;
    chest.advance(chest.last+900,false);
    CHECK(chest.position==-800);
    chest.demand=-1;
    tick(5);
    CHECK(chest.endpoint()==2);
}

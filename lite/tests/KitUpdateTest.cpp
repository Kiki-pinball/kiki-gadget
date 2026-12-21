#include "KitUpdate.h"
#include "Staging.h"
#include <fstream>
#include <iostream>

using namespace kiki::lite;
#define CHECK(expr) do { if (!(expr)) { std::cerr << __LINE__ << ": " #expr "\n"; return 1; } } while (0)

static std::string metadata(const std::string &version, const std::string &name, bool duplicate = false) {
    const auto asset = "{\"name\":\"" + name + "\",\"state\":\"uploaded\",\"size\":512,"
        "\"browser_download_url\":\"https://github.com/Kiki-pinball/kiki/releases/download/v" +
        version + "/" + name + "\",\"digest\":\"sha256:" + std::string(64,'b') + "\"}";
    return "{\"tag_name\":\"v" + version + "\",\"draft\":false,\"prerelease\":false,\"assets\":[" +
        asset + (duplicate ? "," + asset : "") + "]}";
}

int main() {
    std::wstring why;
    ReleaseAsset asset;
    UpdateOffer offer;
    const auto file = kit::archiveName();
    CHECK(!parseRelease(metadata("99.0",file,true),asset));
    CHECK(!parseRelease(metadata("99.0","other.zip"),asset));
    CHECK(!parseRelease(metadata("invalid",file),asset));
    auto wrong = metadata("99.0",file);
    wrong.replace(wrong.find("github.com"),10,"other.test");
    CHECK(!parseRelease(wrong,asset));
    auto prerelease = metadata("99.0",file);
    prerelease.replace(prerelease.find("false"),5,"true");
    CHECK(!parseRelease(prerelease,asset));
    for (auto version : {"0.1",KIKI_KIT_VERSION}) {
        CHECK(parseRelease(metadata(version,file),asset));
        CHECK(kit::prepareOffer(asset,offer,why) && !offer.stage);
    }
    CHECK(parseRelease(metadata("99.0",file),asset));
    CHECK(kit::prepareOffer(asset,offer,why) && offer.stage && offer.kitVersion == "99.0");

    Staging tmp;
    CHECK(tmp.begin(fs::temp_directory_path(),why));
    const auto current = tmp.path() / "current", next = tmp.path() / "next";
    for (auto dir : {current,next}) {
        fs::create_directories(dir / "kiki");
        std::ofstream(dir / "BUILD.txt") << "Public " << (dir == current ? KIKI_KIT_VERSION : "99.0")
                                         << " " << kit::target << "\n";
        std::ofstream(dir / "README.txt") << (dir == current ? "before" : "after");
#ifdef __APPLE__
        fs::create_directory(dir / "notices");
        fs::create_directory(dir / "kiki-gadget-lite.app");
#else
        fs::create_directory(dir / "docs");
        std::ofstream(dir / "kiki-gadget-lite") << "test";
#endif
    }
    std::ofstream(current / "saves") << "kept";
    bool restored = false, attempted = false;
    CHECK(!kit::activate(current,next,[&] { attempted = true; return false; },restored));
    CHECK(restored && attempted);
    std::string contents;
    CHECK(std::ifstream(current / "README.txt") >> contents && contents == "before");
    fs::rename(current / "README.txt",current / "original");
    fs::create_symlink(current / "saves",current / "README.txt");
    CHECK(!kit::activate(current,next,[] { return true; },restored));
    fs::remove(current / "README.txt");
    fs::rename(current / "original",current / "README.txt");
    CHECK(kit::activate(current,next,[] { return true; },restored));
    CHECK(std::ifstream(current / "README.txt") >> contents && contents == "after");
    CHECK(std::ifstream(next / "README.txt") >> contents && contents == "before");
    CHECK(std::ifstream(current / "saves") >> contents && contents == "kept");
    return 0;
}

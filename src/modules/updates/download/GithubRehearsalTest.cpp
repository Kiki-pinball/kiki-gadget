// The normal test uses a temporary gh.exe fixture and needs no account.
// --live-list is an explicit read-only check of the signed-in developer's CLI.
#include "GithubRehearsal.h"
#include "../sources/PipelineBuild.h"
#include "../sources/RuntimeUpdates.h"
#include "PublisherKey.h"
#include <windows.h>
#include <cstdio>
#include <iostream>
#include <cstdlib>

namespace {
using namespace kiki::native;
namespace fs = std::filesystem;
constexpr auto repo="repos/Kiki-pinball/kiki/releases";
constexpr auto tag="v500.0.0";
constexpr auto plugin="kiki-vpx-plugin-v500.0.0-windows-x64.zip";
constexpr auto feed="kiki-stable-feed.json";
const std::string base="https://github.com/Kiki-pinball/kiki/releases/download/v500.0.0/";

std::string hash(const std::string &body) {
    std::string result;
    if (!update::sha256Bytes(body,&result,nullptr)) std::abort();
    return result;
}

std::string entry(int id, const std::string &name, const std::string &body, const std::string &root=base) {
    return "{\"id\":"+std::to_string(id)+",\"state\":\"uploaded\",\"name\":\""+name+
        "\",\"browser_download_url\":\""+root+name+"\",\"size\":"+std::to_string(body.size())+
        ",\"digest\":\"sha256:"+hash(body)+"\"}";
}

int fixture(int count,char **args) {
    if ((count!=5 && count!=7) || std::string(args[2])!="--hostname" || std::string(args[3])!="github.com")
        return 1;
    const std::string endpoint=args[count-1];
    const std::string prefix=repo;
    if (count==7) {
        if (std::string(args[4])!="-H" || std::string(args[5])!="Accept: application/octet-stream") return 2;
        if (endpoint==prefix+"/assets/1") std::cout<<(std::getenv("KIKI_TEST_CORRUPT") ? "fail" : "full");
        else if (endpoint==prefix+"/assets/3") std::cout<<"{}";
        else if (endpoint==prefix+"/assets/4") std::cout<<"plugin";
        else return 3;
        return 0;
    }
    std::string release="{\"id\":7,\"tag_name\":\""+std::string(tag)+
        "\",\"draft\":false,\"prerelease\":false,\"assets\":["+
        entry(1,"kiki-gadget.exe","full")+","+
        entry(3,feed,"{}")+","+entry(4,plugin,"plugin")+"]}";
    if (std::getenv("KIKI_TEST_OLDER")) {
        for (auto at=release.find(tag); at!=std::string::npos; at=release.find(tag))
            release.replace(at,std::string(tag).size(),"v0.0.1");
    }
    if (endpoint==prefix+"?per_page=10") std::cout<<"["<<release<<"]";
    else if (endpoint==prefix+"/latest" || endpoint==prefix+"/tags/"+tag) std::cout<<release;
    else if (endpoint==prefix+"/tags/developer-files")
        std::cout<<R"({"tag_name":"developer-files","draft":false,"prerelease":false,"assets":[)"
                 <<entry(3,"kiki-stable-feed-v500.0.0.json","{}",
                          "https://github.com/Kiki-pinball/kiki/releases/download/developer-files/")<<"]}";
    else return 4;
    return 0;
}
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#expr); return 1; } } while(false)
}

int main(int argc,char **argv) {
    if (argc>1 && std::string(argv[1])=="api") return fixture(argc,argv);
    const std::atomic<bool> cancel{false};
    CHECK(pipeline::releaseChecksEnabled() && pipeline::configured() && !pipeline::installedRun());
    if (argc==2 && std::string(argv[1])=="--live-list") {
        json::Value list;
        CHECK(pipeline::releases("Kiki-pinball/kiki",list,cancel));
        std::cout<<"Accessible releases: "<<list.array().size()<<"\n";
        return 0;
    }
    const auto work=fs::temp_directory_path()/("Kiki update test "+std::to_string(GetCurrentProcessId()));
    CHECK(fs::create_directory(work));
    struct Cleanup { fs::path path; ~Cleanup(){ std::error_code ec; fs::remove_all(path,ec); } } cleanup{work};
    fs::copy_file(fs::absolute(argv[0]),work/"gh.exe");
    CHECK(!_wputenv_s(L"PATH",work.c_str()));
    const auto out=work/"download";
    {
        pipeline::Build build;
        CHECK(!_putenv_s("KIKI_TEST_OLDER","1"));
        CHECK(pipeline::latest(build,work,cancel));
        CHECK(pipeline::standing(build)==pipeline::Standing::Older);
        CHECK(!build.app.id && build.app.url.empty());
        CHECK(!pipeline::download(pipeline::repo,build.app,out,cancel));
        CHECK(!_putenv_s("KIKI_TEST_OLDER",""));
        CHECK(pipeline::latest(build,work,cancel));
        CHECK(build.version=="500.0.0" && pipeline::standing(build)==pipeline::Standing::Newer);
        CHECK(pipeline::standing(build,0,build.version)==pipeline::Standing::Current);
        CHECK(pipeline::download(pipeline::repo,build.app,out,cancel));
        CHECK(pipeline::hash(out)==hash("full"));
        CHECK(!pipeline::download(pipeline::repo,build.app,out,cancel));
        CHECK(fs::remove(out));
        // Correct metadata and byte count, but different downloaded bytes.
        CHECK(!_putenv_s("KIKI_TEST_CORRUPT","1"));
        CHECK(!pipeline::download(pipeline::repo,build.app,out,cancel) && !fs::exists(out));
        CHECK(!_putenv_s("KIKI_TEST_CORRUPT",""));
        build.app.sha=std::string(64,'a');
        CHECK(!pipeline::download(pipeline::repo,build.app,out,cancel) && !fs::exists(out));
    }
    std::string body;
    std::wstring error;
    CHECK(downloadHttpsBytes(runtime_updates::publicFeed,128*1024,&body,&error) && body=="{}");
    const std::wstring versioned = std::wstring(runtime_updates::developerFeedPrefix)+L"500.0.0.json";
    CHECK(downloadHttpsBytes(versioned,128*1024,&body,&error) && body=="{}");
    CHECK(!downloadHttpsBytes(versioned+L"?test",128*1024,&body,&error));
    CHECK(!downloadHttpsBytes(std::wstring(runtime_updates::developerFeedPrefix)+L"500.0.1.json",128*1024,&body,&error));
    CHECK(downloadHttpsBytes(versioned,128*1024,&body,&error) && body=="{}");
    update::Contract contract;
    const std::vector<uint8_t> key(kEmbeddedPublisherPublicKey.begin(),kEmbeddedPublisherPublicKey.end());
    CHECK(!update::verifySignedFeedContract(body,key,&contract,&error));
    CHECK(!downloadHttpsBytes(runtime_updates::publicFeed,1,&body,&error) && body.empty());
    const std::string url=base+plugin;
    const std::wstring package(url.begin(),url.end());
    CHECK(downloadVerifiedFile(package,out.wstring(),6,hash("plugin"),&error));
    CHECK(fs::remove(out));
    CHECK(!downloadVerifiedFile(package,out.wstring(),6,hash("plugin"),&error,[](uint64_t){return false;}));
    CHECK(!fs::exists(out));
    CHECK(!rehearsal::metadataUrl(L"https://api.github.com/repos/another/kiki/releases/latest"));
    CHECK(!rehearsal::assetUrl(L"https://other.invalid/releases/download/v500.0.0/kiki-gadget.exe"));
    CHECK(!rehearsal::asset(package+L"?x",out.wstring(),6,hash("plugin"),{},&error));
    CHECK(!rehearsal::asset(L"https://github.com/Kiki-pinball/kiki/releases/download/v500.0.0/other.exe",
                            out.wstring(),6,hash("plugin"),{},&error));
    CHECK(!rehearsal::asset(package,out.wstring(),7,hash("plugin"),{},&error));
    CHECK(!_wputenv_s(L"PATH",L""));
    CHECK(!downloadHttpsBytes(runtime_updates::publicFeed,128*1024,&body,&error) && !error.empty());
    return 0;
}

// Local Windows previews only. gh owns authentication. No credentials enter
// the app or the feed, and no server-provided URL is passed to the CLI.
#include "GithubRehearsal.h"
#include "../sources/GithubCli.h"
#include "../policy/ReleaseVersion.h"
#include "../sources/RuntimeUpdates.h"
#include "../../../core/Json.h"
#include <atomic>
#include <filesystem>

namespace kiki::native::rehearsal {
namespace {
constexpr wchar_t listUrl[]=L"https://api.github.com/repos/Kiki-pinball/kiki/releases?per_page=10";
constexpr wchar_t latestUrl[]=L"https://api.github.com/repos/Kiki-pinball/kiki/releases/latest";
constexpr wchar_t root[]=L"https://github.com/Kiki-pinball/kiki/releases/download/";
constexpr wchar_t apiRoot[]=L"Kiki-pinball/kiki/releases";
constexpr uint64_t metadataLimit=2*1024*1024;

bool fail(std::wstring *error) {
    if (error) *error=L"GitHub rehearsal failed. Check gh auth status for github.com, repository read access and release assets.";
    return false;
}

bool read(const std::wstring &suffix, uint64_t limit, std::string &body) {
    std::error_code ec;
    const auto temp=std::filesystem::temp_directory_path(ec);
    if (ec) return false;
    static std::atomic<uint64_t> sequence{};
    const auto file=temp/(L"kiki-gh-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                          std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++sequence));
    return github_cli::api(apiRoot+suffix,suffix.rfind(L"/assets/",0)==0,file,limit,{},&body);
}

std::string field(const json::Value &doc, const char *name) {
    const auto *value=doc.find(name);
    return value && value->isString() ? value->string() : "";
}

bool validTag(const std::string &tag) {
    update_policy::ReleaseVersion version;
    return tag.size()>1 && tag.size()<=33 && tag.front()=='v' &&
        tag.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-")==std::string::npos &&
        update_policy::parseReleaseVersion(std::string_view(tag).substr(1),&version);
}

// Resolve even a signed feed's download URL back to a unique asset on its
// exact tag. Never substitute an asset from a newer release.
bool resolve(const std::string &tag, const std::string &name, uint64_t &bytes,
             const std::string &sha, std::wstring &endpoint) {
    std::string body;
    const std::wstring suffix=tag.empty() ? L"/latest" : L"/tags/"+std::wstring(tag.begin(),tag.end());
    json::Value release;
    if (!read(suffix,metadataLimit,body) || !json::parse(body,&release,nullptr,metadataLimit)) return false;
    for (const auto key: {"draft","prerelease"})
        if (!release.find(key) || release.find(key)->boolean(true)) return false;
    const auto actual=field(release,"tag_name");
    const auto *assets=release.find("assets");
    if ((tag.empty() ? !validTag(actual) : actual!=tag) || !assets || !assets->isArray()) return false;
    const auto url=std::string("https://github.com/Kiki-pinball/kiki/releases/download/")+actual+"/"+name;
    for (const auto &item:assets->array()) {
        if (field(item,"name")!=name) continue;
        uint64_t id{},size{};
        if (!endpoint.empty() || field(item,"state")!="uploaded" || field(item,"browser_download_url")!=url ||
            !item.find("id") || !item.find("id")->unsignedInteger(&id) || !id ||
            !item.find("size") || !item.find("size")->unsignedInteger(&size) || !size ||
            (bytes && bytes!=size) || (!sha.empty() && field(item,"digest")!="sha256:"+sha)) return false;
        bytes=size;
        endpoint=L"/assets/"+std::to_wstring(id);
    }
    return !endpoint.empty();
}
}

bool metadataUrl(const std::wstring &url) {
    return url==listUrl || url==latestUrl || url==runtime_updates::publicFeed ||
           url.rfind(runtime_updates::developerFeedPrefix,0)==0;
}

bool metadata(const std::wstring &url,uint64_t limit,std::string &body,std::wstring *error) {
    body.clear();
    if (error) error->clear();
    if (url==listUrl || url==latestUrl)
        return read(url==listUrl ? L"?per_page=10" : L"/latest",limit,body) || fail(error);
    uint64_t size{};
    std::wstring endpoint;
    std::string tag, name="kiki-stable-feed.json";
    if (url!=runtime_updates::publicFeed) {
        if (url.rfind(runtime_updates::developerFeedPrefix,0)!=0) return fail(error);
        const auto suffix=url.substr(std::size(runtime_updates::developerFeedPrefix)-1);
        if (suffix.size()<=5 || suffix.substr(suffix.size()-5)!=L".json" ||
            suffix.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-")!=suffix.npos ||
            !validTag("v"+std::string(suffix.begin(),suffix.end()-5))) return fail(error);
        tag="developer-files";
        name="kiki-stable-feed-v"+std::string(suffix.begin(),suffix.end());
    }
    if (!resolve(tag,name,size,{},endpoint) ||
        size>limit || !read(endpoint,size,body) || body.size()!=size) {
        body.clear();
        return fail(error);
    }
    // The caller verifies the publisher signature with the normal embedded key.
    return true;
}

bool assetUrl(const std::wstring &url) { return url.rfind(root,0)==0; }

bool asset(const std::wstring &url,const std::wstring &destination,uint64_t bytes,
           const std::string &sha,const DownloadProgress &progress,std::wstring *error) {
    if (!assetUrl(url) || !bytes || sha.size()!=64) return fail(error);
    const auto relative=url.substr(std::size(root)-1);
    const auto slash=relative.find(L'/');
    if (slash==std::wstring::npos || relative.find_first_not_of(
        L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-/")!=std::wstring::npos) return fail(error);
    const std::string tag(relative.begin(),relative.begin()+slash);
    const std::string name(relative.begin()+slash+1,relative.end());
    if (!validTag(tag) || (name!="kiki-gadget.exe" &&
        name!="kiki-vpx-plugin-"+tag+"-windows-x64.zip")) return fail(error);
    std::wstring endpoint;
    if (!resolve(tag,name,bytes,sha,endpoint)) return fail(error);
    return github_cli::api(apiRoot+endpoint,true,destination,bytes,[&](uint64_t n){
        return !progress || progress(n);
    }) || fail(error);
}
}

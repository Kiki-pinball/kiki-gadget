#define WIN32_LEAN_AND_MEAN
#include "ScoreSources.h"
#include <windows.h>
#include <algorithm>
#include <cwctype>
#include <set>

namespace kiki::native::scores {
namespace {
std::wstring pathKey(const std::filesystem::path &path) {
    auto key=path.lexically_normal().wstring();
    std::transform(key.begin(),key.end(),key.begin(),[](wchar_t c){return std::towlower(c);});
    return key;
}
bool ordinaryDirectory(const std::filesystem::path &path) {
    const auto attributes=GetFileAttributesW(path.c_str());
    return attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_DIRECTORY) &&
        !(attributes&FILE_ATTRIBUTE_REPARSE_POINT);
}
std::string legacyProfile(const std::filesystem::path &state) {
    const auto name=state.filename().wstring();
    const auto separator=name.rfind(L'-');
    if(separator==std::wstring::npos || !separator || separator+1==name.size())return {};
    if(name.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")!=std::wstring::npos)return {};
    auto profile=std::string(name.begin(),name.end());
    profile[separator]='/';
    return profile;
}
}
std::vector<HistorySource> discoverHistorySources(const std::vector<HistorySource> &known,
    const std::vector<std::filesystem::path> &stateRoots,const std::atomic<bool> &cancel) {
    std::vector<HistorySource> result;
    std::set<std::wstring> paths,roots;
    for(const auto &source:known)
        if(!source.state.empty() && paths.insert(pathKey(source.state)).second)result.push_back(source);
    for(const auto &root:stateRoots) {
        if(cancel.load())break;
        if(root.empty() || !roots.insert(pathKey(root)).second || !ordinaryDirectory(root))continue;
        std::error_code ec;
        std::filesystem::directory_iterator it(root,ec),end;
        while(!ec && it!=end && !cancel.load()) {
            const auto state=it->path();
            if(ordinaryDirectory(state) && ordinaryDirectory(state/L"local_ic") && paths.insert(pathKey(state)).second) {
                const auto events=GetFileAttributesW((state/L"local_ic"/L"events.jsonl").c_str());
                if(events!=INVALID_FILE_ATTRIBUTES && !(events&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))
                    result.push_back({legacyProfile(state),state});
            }
            it.increment(ec);
        }
    }
    return result;
}
}

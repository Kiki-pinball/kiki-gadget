#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ForumDownloadPage.h"
#include "platform/windows/WebDownloadUrl.h"
#include "platform/windows/PortableEnvironment.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace kiki::native::forum {
namespace {
std::string lower(std::string_view value) {
    std::string result(value);
    for (auto &c : result) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return result;
}
std::string htmlDecode(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '&') { result += value[i]; continue; }
        const auto end = value.find(';', i);
        if (end == std::string_view::npos || end-i > 12) { result += '&'; continue; }
        const auto entity = value.substr(i+1, end-i-1);
        if (entity == "amp") result += '&';
        else if (entity == "quot") result += '"';
        else if (entity == "apos") result += '\'';
        else if (entity == "lt") result += '<';
        else if (entity == "gt") result += '>';
        else if (entity == "nbsp") result += ' ';
        else if (!entity.empty() && entity[0] == '#') {
            unsigned number = 0; std::size_t start = 1; unsigned base = 10;
            if (entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X')) { start=2; base=16; }
            bool valid = start < entity.size();
            for (std::size_t n = start; n < entity.size(); ++n) {
                const auto c = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(entity[n])));
                const unsigned digit = c >= '0' && c <= '9' ? c-'0' : c >= 'a' && c <= 'f' ? c-'a'+10 : 99;
                if (digit >= base || number > 0x10ffff/base) { valid=false; break; }
                number = number*base+digit;
            }
            if (!valid || number == 0 || number > 0x10ffff || (number >= 0xd800 && number <= 0xdfff)) { result += '&'; continue; }
            std::wstring character;
            if (number > 0xffff) { number-=0x10000; character += static_cast<wchar_t>(0xd800+(number>>10)); character+=static_cast<wchar_t>(0xdc00+(number&1023)); }
            else character+=static_cast<wchar_t>(number);
            result += utf8(character);
        } else { result += '&'; continue; }
        i=end;
    }
    return result;
}
struct Tag {
    std::string name;
    bool closing = false;
    std::size_t start = 0, content = 0;
    std::map<std::string,std::string> attributes;
    std::string attr(const char *key) const { const auto it=attributes.find(key); return it == attributes.end() ? std::string() : it->second; }
};
std::vector<Tag> tags(std::string_view html) {
    std::vector<Tag> result;
    std::size_t cursor = 0;
    while ((cursor=html.find('<',cursor)) != std::string_view::npos) {
        const std::size_t start=cursor++;
        if (html.substr(start,4) == "<!--") { const auto end=html.find("-->",cursor); if(end==std::string_view::npos)break;Tag ignored; ignored.start=start; ignored.content=end+3; result.push_back(ignored); cursor=end+3;continue; }
        Tag tag;tag.start=start;
        if(cursor<html.size() && html[cursor]=='/') {tag.closing=true;++cursor;}
        const auto nameStart=cursor;
        while(cursor<html.size() && (std::isalnum(static_cast<unsigned char>(html[cursor])) || html[cursor]=='-')) ++cursor;
        if(cursor==nameStart)continue;
        tag.name=lower(html.substr(nameStart,cursor-nameStart));
        while(cursor<html.size() && html[cursor]!='>') {
            if(std::isspace(static_cast<unsigned char>(html[cursor])) || html[cursor]=='/') {++cursor;continue;}
            const auto attributeStart=cursor;
            while(cursor<html.size() && !std::isspace(static_cast<unsigned char>(html[cursor])) && html[cursor]!='=' && html[cursor]!='>')++cursor;
            auto name=lower(html.substr(attributeStart,cursor-attributeStart));
            while(cursor<html.size() && std::isspace(static_cast<unsigned char>(html[cursor])))++cursor;
            std::string value;
            if(cursor<html.size() && html[cursor]=='=') {
                ++cursor;while(cursor<html.size() && std::isspace(static_cast<unsigned char>(html[cursor])))++cursor;
                char quote=0;if(cursor<html.size() && (html[cursor]=='\'' || html[cursor]=='"'))quote=html[cursor++];
                const auto valueStart=cursor;
                while(cursor<html.size() && (quote ? html[cursor]!=quote : !std::isspace(static_cast<unsigned char>(html[cursor])) && html[cursor]!='>'))++cursor;
                value=htmlDecode(html.substr(valueStart,cursor-valueStart));
                if(quote && cursor<html.size())++cursor;
            }
            if(!name.empty())tag.attributes.emplace(std::move(name),std::move(value));
        }
        if(cursor>=html.size())break;
        tag.content=++cursor;
        if(!tag.closing && (tag.name=="script" || tag.name=="style" || tag.name=="textarea")) {
            const auto remaining = lower(html.substr(cursor));
            const auto closing = "</" + tag.name;
            auto end = remaining.find(closing);
            while (end != std::string::npos) {
                const auto delimiter = end + closing.size();
                if (delimiter < remaining.size() &&
                    (remaining[delimiter] == '>' || remaining[delimiter] == '/' ||
                     std::isspace(static_cast<unsigned char>(remaining[delimiter])))) break;
                end = remaining.find(closing, delimiter);
            }
            if(end==std::string::npos)break;
            cursor+=end; const auto close=html.find('>',cursor);if(close==std::string_view::npos)break;cursor=close+1; tag.content=cursor; tag.name.clear(); result.push_back(std::move(tag));
            continue;
        }
        result.push_back(std::move(tag));
        if(result.size()>100000)break;
    }
    return result;
}
std::size_t matchingEnd(const std::vector<Tag> &all, std::size_t index) {
    unsigned depth=1;
    for(std::size_t n=index+1;n<all.size();++n)if(all[n].name==all[index].name) {
        if(all[n].closing) {if(--depth==0)return n;} else ++depth;
    }
    return all.size();
}
bool hasClass(const Tag &tag, std::string_view name) {
    auto classes = tag.attr("class");
    for (auto &c : classes) if (std::isspace(static_cast<unsigned char>(c))) c = ' ';
    return (" " + classes + " ").find(" " + std::string(name) + " ") != std::string::npos;
}
std::wstring textInside(std::string_view html,const std::vector<Tag> &all,std::size_t index) {
    const auto end=matchingEnd(all,index);if(end==all.size())return {};
    std::string text;std::size_t cursor=all[index].content;
    for(auto i=index+1;i<=end;++i) {if(all[i].start>cursor)text+=std::string(html.substr(cursor,all[i].start-cursor))+" ";cursor=all[i].content;}
    auto decoded=wide(htmlDecode(text));std::wstring result;bool space=false;
    for(auto c:decoded) {if(iswspace(c)||c<32)space=true;else {if(space&&!result.empty())result+=L' ';result+=c;space=false;}}
    return result;
}
bool queryIs(std::wstring_view url,std::wstring_view name,std::wstring_view value) {
    auto start=url.find(L'?');if(start==std::wstring_view::npos)return false;
    while(start<url.size()) {++start;auto end=url.find(L'&',start);const auto pair=url.substr(start,end==std::wstring_view::npos?end:end-start);
        if(pair==std::wstring(name)+L"="+std::wstring(value))return true;
        if(end==std::wstring_view::npos)break;
        start=end;}
    return false;
}
bool genericDownloadName(std::wstring_view name) {
    std::wstring normalized(name);
    for (auto &c : normalized) c = static_cast<wchar_t>(towlower(c));
    return normalized.empty() || normalized == L"download" || normalized == L"download file";
}
void readFileRow(std::string_view html, const std::vector<Tag> &all,
                 std::size_t link, std::wstring_view pageUrl, DownloadChoice &choice) {
    // IP.Board puts the filename beside its generic Download anchor. Only use
    // an enclosing row with this one file URL, never the whole list of files.
    for (std::size_t index = link; index-- > 0;) {
        const auto &tag = all[index];
        if (tag.closing || (tag.name != "li" && tag.name != "tr" && tag.name != "div")) continue;
        const auto end = matchingEnd(all, index);
        if (end == all.size() || end <= link) continue;
        bool otherFile = false;
        for (auto n = index + 1; n < end; ++n) {
            if (all[n].closing || all[n].name != "a") continue;
            const auto target = resolveUrl(pageUrl, wide(all[n].attr("href")));
            if (providerForUrl(target) == Provider::VPForums &&
                queryIs(target, L"do", L"do_download") && target != choice.url) {
                otherFile = true;
                break;
            }
        }
        if (otherFile) return;
        for (auto n = index + 1; n < end; ++n) {
            const auto &candidate = all[n];
            if (candidate.closing) continue;
            if (candidate.name == "h3" || candidate.name == "h4" ||
                candidate.name == "strong" || hasClass(candidate, "filename")) {
                const auto name = textInside(html, all, n);
                if (!genericDownloadName(name)) {
                    choice.name = name;
                    return;
                }
            }
        }
        // Some older skins use unadorned table cells or div text instead.
        auto rowText = textInside(html, all, index);
        const auto buttonText = textInside(html, all, link);
        const auto buttonAt = buttonText.empty() ? std::wstring::npos : rowText.find(buttonText);
        if (buttonAt != std::wstring::npos) rowText.erase(buttonAt, buttonText.size());
        const auto first = rowText.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos) continue;
        rowText = rowText.substr(first, rowText.find_last_not_of(L" \t\r\n") - first + 1);
        if (!genericDownloadName(rowText)) {
            choice.name = std::move(rowText);
            return;
        }
    }
}
}
bool DownloadFlow::visit(const std::wstring &url, std::wstring *error) {
    if (std::find(visited.begin(), visited.end(), url) != visited.end()) {
        if (error) *error = L"The site repeated a download page. Open the page to check its requirements.";
        return false;
    }
    if (visited.size() >= 16) {
        if (error) *error = L"The site exceeded the download page limit.";
        return false;
    }
    visited.push_back(url);
    return true;
}
Provider providerForUrl(std::wstring_view url) {
    if(url.substr(0,8)!=L"https://")return Provider::None;
    const auto end=url.find_first_of(L"/?#",8);auto host=std::wstring(url.substr(8,end==std::wstring_view::npos?end:end-8));
    for(auto &c:host)c=static_cast<wchar_t>(towlower(c));
    if(host==L"vpuniverse.com" || host==L"www.vpuniverse.com")return Provider::VPUniverse;
    if(host==L"vpforums.org" || host==L"www.vpforums.org")return Provider::VPForums;
    return Provider::None;
}
const wchar_t *providerName(Provider provider) {return provider==Provider::VPForums?L"VPForums":provider==Provider::VPUniverse?L"VPUniverse":L"Unknown site";}
std::wstring resolveUrl(std::wstring_view base,std::wstring_view reference) {
    if(reference.empty() || reference.find_first_of(L"\r\n\\")!=std::wstring_view::npos)return {};
    if(reference.substr(0,8)==L"https://")return std::wstring(reference);
    if(reference.substr(0,2)==L"//")return L"https:"+std::wstring(reference);
    if(reference.find(L':')!=std::wstring_view::npos || base.substr(0,8)!=L"https://")return {};
    const auto originEnd=base.find_first_of(L"/?#",8);const auto origin=base.substr(0,originEnd);
    if(reference[0]==L'/')return std::wstring(origin)+std::wstring(reference);
    const auto path=base.substr(0,base.find_first_of(L"?#"));
    if(reference[0]==L'?')return std::wstring(path)+std::wstring(reference);
    if (path.find(L'/', 8) == std::wstring_view::npos) return std::wstring(path) + L"/" + std::wstring(reference);
    const auto slash=path.rfind(L'/');return std::wstring(path.substr(0,slash+1))+std::wstring(reference);
}
std::vector<MemberProfile> vpUniverseMembers(std::string_view html) {
    std::vector<MemberProfile> profiles;
    if (html.size() > 2 * 1024 * 1024) return profiles;
    const auto all = tags(html);
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].closing || all[i].name != "ol" || !hasClass(all[i], "cStream_members")) continue;
        const auto end = matchingEnd(all, i);
        if (end == all.size()) return {};
        while (++i < end) {
            if (all[i].closing || all[i].name != "h2" || !hasClass(all[i], "ipsStreamItem_title")) continue;
            const auto heading = matchingEnd(all, i);
            if (heading >= end) return {};
            for (size_t j = i + 1; j < heading; ++j) {
                if (all[j].closing || all[j].name != "a" || matchingEnd(all, j) >= heading) continue;
                profiles.push_back({textInside(html, all, j), wide(all[j].attr("href"))});
            }
            i = heading;
        }
    }
    return profiles;
}

std::string hiddenFormValue(std::string_view html,std::string_view name) {
    for(const auto &tag:tags(html))if(tag.name=="input"&&tag.attr("name")==name&&lower(tag.attr("type"))=="hidden")return tag.attr("value");
    return {};
}
bool vpForumsSignedInPage(std::string_view html) {
    for (const auto &tag : tags(html)) {
        if (tag.name != "a" || tag.closing) continue;
        const auto url = resolveUrl(L"https://www.vpforums.org/index.php", wide(tag.attr("href")));
        if (providerForUrl(url) == Provider::VPForums && queryIs(url, L"do", L"logout")) return true;
    }
    return false;
}
std::wstring describeDownloadPage(Provider provider,std::wstring_view url,std::string_view html) {
    if(provider==Provider::None || html.size()>4*1024*1024)return L"page too large or off-site";
    /* "do=confirm_download[hash,agreed]" for a same-site link; names only. */
    const auto shape=[&](const std::wstring &target)->std::wstring {
        if(providerForUrl(target)!=provider)return {};
        const auto q=target.find(L'?');if(q==std::wstring::npos)return {};
        std::wstring action,names;std::size_t start=q+1;
        while(start<=target.size()) {
            auto end=target.find(L'&',start);if(end==std::wstring::npos)end=target.size();
            const auto pair=target.substr(start,end-start);const auto eq=pair.find(L'=');
            const auto name=pair.substr(0,eq);
            if(name==L"do")action=eq==std::wstring::npos?L"":pair.substr(eq+1);
            else if(!name.empty()) {if(!names.empty())names+=L",";names+=name;}
            start=end+1;
        }
        return action.empty()?std::wstring():L"do="+action+L"["+names+L"]";
    };
    std::map<std::wstring,unsigned> anchors,forms;bool disclaimer=false,agree=false;
    const auto all=tags(html);
    for(const auto &tag:all) {
        if(tag.closing)continue;
        if(tag.attr("id")=="disclaimer")disclaimer=true;
        if(tag.attr("id")=="agree_disclaimer")agree=true;
        if(tag.name=="a") {const auto s=shape(resolveUrl(url,wide(tag.attr("href"))));if(!s.empty())++anchors[s];}
        if(tag.name=="form") {
            auto s=shape(resolveUrl(url,wide(tag.attr("action"))));
            if(s.empty()&&!tag.attr("action").empty())s=L"other";
            if(!s.empty())++forms[wide(lower(tag.attr("method")))+L" "+s];
        }
    }
    unsigned loose=0;
    for(std::size_t at=0;(at=html.find("do_download",at))!=std::string_view::npos;at+=11)++loose;
    unsigned linked=0;for(const auto &[shapeText,count]:anchors)if(shapeText.find(L"do=do_download")!=std::wstring::npos)linked+=count;
    std::wstring line=L"anchors:";
    for(const auto &[shapeText,count]:anchors)line+=L" "+shapeText+L"x"+std::to_wstring(count);
    if(anchors.empty())line+=L" none";
    line+=L" forms:";for(const auto &[shapeText,count]:forms)line+=L" "+shapeText+L"x"+std::to_wstring(count);
    if(forms.empty())line+=L" none";
    line+=std::wstring(L" disclaimer=")+(disclaimer?L"yes":L"no")+L" agree=" + (agree?L"yes":L"no")+
        L" do_download_mentions="+std::to_wstring(loose)+L" (in anchors "+std::to_wstring(linked)+L")";
    return line;
}
DownloadPage parseDownloadPage(Provider provider,std::wstring_view url,std::string_view html) {
    DownloadPage result;if(provider==Provider::None || html.size()>4*1024*1024)return result;
    const auto all=tags(html);std::set<std::wstring> seen;
    for(std::size_t i=0;i<all.size();++i) {
        if(all[i].closing || all[i].name!="li" || !hasClass(all[i],"ipsDataItem"))continue;
        const auto end=matchingEnd(all,i);if(end==all.size())continue;
        DownloadChoice choice;
        for(auto n=i+1;n<end;++n) {
            if(all[n].name=="h4"&&!all[n].closing)choice.name=textInside(html,all,n);
            if(all[n].name=="p"&&!all[n].closing)choice.detail=textInside(html,all,n);
            if(all[n].name=="a"&&all[n].attr("data-action")=="download")choice.url=resolveUrl(url,wide(all[n].attr("href")));
        }
        if(!choice.name.empty() && (providerForUrl(choice.url)==provider || web_download::megaLink(choice.url)) && seen.insert(choice.url).second)result.choices.push_back(std::move(choice));
    }
    if(!result.choices.empty()) {result.kind=DownloadPage::Kind::ChooseFile;return result;}
    for(std::size_t i=0;i<all.size();++i)if(!all[i].closing&&all[i].attr("id")=="disclaimer")result.message=textInside(html,all,i);
    /* Invision Power Board 3 (VPForums) walks showfile -> confirm_download
     * -> do_download, which serves the file, one link per file record. The
     * confirm page shows its disclaimer's agree link beside the file links
     * (seen live 2026-09-18); agreeing only reloads that page, so the file
     * links win and the agree link is a fallback for a page without them. */
    std::vector<DownloadChoice> files;std::wstring agreeUrl;
    for(std::size_t i=0;i<all.size();++i) {
        const Tag &tag=all[i];
        if(tag.closing||tag.name!="a")continue;
        const auto target=resolveUrl(url,wide(tag.attr("href")));
        if (web_download::megaLink(target) && tag.attr("data-action") == "download" && seen.insert(target).second) {
            auto name=textInside(html,all,i);
            if (name.empty() || name.find(L"https://") != name.npos) name=L"MEGA download";
            files.push_back({name,L"Hosted on MEGA",target}); continue;
        }
        if(providerForUrl(target)!=provider)continue;
        if(provider==Provider::VPForums&&tag.attr("id")=="agree_disclaimer"&&!result.message.empty()&&agreeUrl.empty()) {
            agreeUrl=target;continue;
        }
        if(provider==Provider::VPForums&&queryIs(target,L"do",L"do_download")&&target!=url&&seen.insert(target).second) {
            DownloadChoice file;file.url=target;file.name=textInside(html,all,i);
            if(genericDownloadName(file.name))readFileRow(html,all,i,url,file);
            if(genericDownloadName(file.name))file.name=L"File "+std::to_wstring(files.size()+1)+L" (filename unavailable)";
            files.push_back(std::move(file));
            continue;
        }
        const bool download=provider==Provider::VPUniverse ? queryIs(target,L"do",L"download") : queryIs(target,L"do",L"confirm_download");
        if(download&&target!=url&&result.nextUrl.empty())result.nextUrl=target;
    }
    if(files.size()>1) {result.kind=DownloadPage::Kind::ChooseFile;result.choices=std::move(files);return result;}
    if(files.size()==1) {result.kind=DownloadPage::Kind::Continue;result.nextUrl=files.front().url;return result;}
    if(!agreeUrl.empty()) {result.kind=DownloadPage::Kind::Confirm;result.nextUrl=agreeUrl;return result;}
    if(!result.nextUrl.empty()) { result.kind=DownloadPage::Kind::Continue; return result; }
    // A description may provide the pack directly. Do not pick up links in
    // comments or signatures, and let the forum's download/terms flow win.
    for (std::size_t i=0; i<all.size(); ++i) {
        if (all[i].closing) continue;
        const bool description = all[i].attr("data-role") == "downloadDescription" ||
                                 all[i].attr("itemprop") == "description";
        if (!description) continue;
        const auto end = matchingEnd(all, i);
        if (end == all.size()) continue;
        for (auto n=i+1; n<end; ++n) {
            if (all[n].closing || all[n].name != "a") continue;
            const auto target = resolveUrl(url, wide(all[n].attr("href")));
            if (!web_download::megaLink(target) || !seen.insert(target).second) continue;
            auto name = textInside(html, all, n);
            // Naked links contain the key; keep them out of the chooser text.
            if (name.empty() || name.find(L"https://") != name.npos)
                name = L"MEGA download " + std::to_wstring(result.choices.size()+1);
            result.choices.push_back({name, L"Opens MEGA to choose and download files", target});
        }
    }
    if (!result.choices.empty()) result.kind=DownloadPage::Kind::ChooseFile;
    return result;
}
}

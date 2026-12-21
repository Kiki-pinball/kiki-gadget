#include "TableSetupReview.h"
#include "modules/updates/installation/IniFileDetail.h"
#include <algorithm>

namespace kiki::native::table_setup_review {
namespace m = machine_defaults;
namespace d = maintenance::detail;
namespace {
struct Group {
    std::string id, section, prefix, kind;
    std::vector<m::Entry> entries;
    Choice choice;
};
std::string value(const Group &g,const std::string &key,const std::string *global) {
    if(global) {
        const auto found=d::locate(*global,g.section,key);
        return found.keyStart==std::string::npos ? "VPX default" : found.rawValue;
    }
    for(const auto &e:g.entries)if(d::lower(e.key)==d::lower(key))return e.value;
    return "VPX default";
}
std::string describe(const Group &g,const std::string *global) {
    if(g.kind=="pov")return global ? "Each table's own POV" : std::to_string(g.entries.size())+" camera settings";
    const auto get=[&](const char *suffix) { return value(g,g.prefix+suffix,global); };
    if(g.kind=="size")return get("Width")+" x "+get("Height");
    if(g.kind=="position")return "X: "+get("WndX")+", Y: "+get("WndY");
    const auto v=value(g,g.entries.front().key,global);
    if(g.kind=="output") {
        if(v=="0")return "Disabled";
        if(v=="1")return "Floating window";
        if(v=="2")return "Embedded in playfield";
    }
    return v;
}
}
bool build(const std::string &source,const std::string &global,bool selectSaved,Review *result,std::wstring *error) {
    *result={};std::vector<m::Entry> entries;
    if(!m::parse(source,&entries,error) || !m::validatePreferences(entries,error))return false;
    std::vector<Group> groups;
    for(const auto &e:entries) {
        if(!m::isViewPreference(e)) { ++result->advanced;continue; }
        const auto section=d::lower(e.section),key=d::lower(e.key);
        std::string kind,title,prefix=e.section;
        if(section=="tableoverride") {
            prefix=key.rfind("viewcab",0)==0 ? "viewcab" : key.rfind("viewfss",0)==0 ? "viewfss" : "viewdt";
            kind="pov";title=prefix=="viewcab" ? "Cabinet POV" : prefix=="viewdt" ? "Desktop POV" : "Full single-screen POV";
        } else {
            title=section=="scoreview" ? "Score display" : section=="topper" ? "Topper" : "Backglass";
            const auto suffix=key.substr(section.size());
            if(suffix=="width" || suffix=="height") { kind="size";title+=" size"; }
            else if(suffix=="wndx" || suffix=="wndy") { kind="position";title+=" position"; }
            else if(suffix=="output") { kind="output";title+=" mode"; }
            else { kind=key;title+=suffix=="rotation" ? " rotation" : suffix=="display" ? " monitor" : " / "+e.key; }
        }
        const auto id=section+"/"+d::lower(prefix)+"/"+kind;
        auto group=std::find_if(groups.begin(),groups.end(),[&](const Group &g){return g.id==id;});
        if(group==groups.end()) {
            groups.push_back({id,e.section,prefix,kind,{}, {title,{},{},{},selectSaved}});group=groups.end()-1;
        }
        group->entries.push_back(e);
        const auto inherited=d::locate(global,e.section,e.key);
        if(section!="tableoverride" && inherited.keyStart!=std::string::npos && inherited.rawValue==e.value)++result->inherited;
        else group->choice.overrides.push_back(e);
    }
    for(auto &g:groups)if(!g.choice.overrides.empty()) {
        g.choice.globalValue=describe(g,&global);g.choice.sourceValue=describe(g,nullptr);
        result->choices.push_back(std::move(g.choice));
    }
    return true;
}
bool compose(const std::string &profile,const Review &review,std::string *result,std::wstring *error) {
    if(!m::withoutViewPreferences(profile,result,error))return false;
    std::vector<m::Entry> chosen;
    for(const auto &choice:review.choices)if(choice.selected)
        chosen.insert(chosen.end(),choice.overrides.begin(),choice.overrides.end());
    *result=m::preview(*result,"",chosen).after;
    std::vector<m::Entry> verify;
    return m::parse(*result,&verify,error) && m::validatePreferences(verify,error);
}
}

#include "MachineTableDefaults.h"
#include "StarterSettings.h"
#include "modules/updates/installation/IniFileDetail.h"
#include <set>
#include <filesystem>

namespace kiki::native::machine_defaults {
namespace d = maintenance::detail;
namespace {
void erase(std::string &bytes, const d::IniLocation &where) {
    for (auto it=where.keyLines.rbegin();it!=where.keyLines.rend();++it) bytes.erase(it->first,it->second-it->first);
}
void put(std::string &bytes, const Entry &entry) {
    const auto found=d::locate(bytes,entry.section,entry.key);
    const auto newline=d::newlineOf(bytes);
    // spliceSetting expects the section to end in a newline when inserting.
    if (found.keyStart==std::string::npos && found.sectionFound && found.sectionEnd==bytes.size() && !bytes.empty() && bytes.back()!='\n') bytes+=newline;
    d::spliceSetting(&bytes,d::locate(bytes,entry.section,entry.key),entry.section,entry.key+" = "+entry.value+newline,newline);
}
bool fail(std::wstring *error,const std::wstring &message) { if(error)*error=message;return false; }
}
bool parse(const std::string &bytes,std::vector<Entry> *entries,std::wstring *error) {
    entries->clear();
    if(bytes.size()>65536 || bytes.find('\0')!=std::string::npos) return fail(error,L"Use a text INI of at most 64 KB.");
    std::set<std::string> seen; std::string section; size_t start=0;
    while(start<bytes.size()) {
        auto end=bytes.find('\n',start);if(end==std::string::npos)end=bytes.size();
        auto line=d::trim(std::string_view(bytes).substr(start,end-start));
        if(start==0 && line.substr(0,3)=="\xef\xbb\xbf")line.remove_prefix(3);
        start=end+1;
        if(line.empty() || line.front()==';' || line.front()=='#')continue;
        if(line.front()=='[' && line.back()==']') { section=std::string(d::trim(line.substr(1,line.size()-2))); if(section.empty())return fail(error,L"An INI section cannot be empty.");continue; }
        const auto equals=line.find('=');
        if(section.empty() || equals==std::string::npos || d::trim(line.substr(0,equals)).empty())return fail(error,L"Use [Section] headings and Key = value lines.");
        Entry entry{section,std::string(d::trim(line.substr(0,equals))),std::string(d::trim(line.substr(equals+1)))};
        if(!seen.insert(d::lower(section)+"\n"+d::lower(entry.key)).second)return fail(error,L"Remove duplicate settings so each preference has one clear value.");
        entries->push_back(std::move(entry));
        if(entries->size()>256)return fail(error,L"Keep this reusable profile to 256 settings or fewer.");
    }
    if(error)error->clear();
    return true;
}
bool validatePreferences(const std::vector<Entry> &entries,std::wstring *error) {
    for(const auto &entry:entries) {
        if(d::lower(entry.section)=="defaultcamera")
            return fail(error,L"[DefaultCamera] belongs in VPX global settings. Import a table's [TableOverride] POV for reusable table overrides instead.");
        if(d::lower(entry.section)=="scoreview" && d::lower(entry.key)=="scoreviewoutput" &&
           entry.value!="0" && entry.value!="1" && entry.value!="2")
            return fail(error,L"ScoreViewOutput must be 0 (disabled), 1 (floating), or 2 (embedded).");
    }
    return true;
}
bool read(const std::wstring &path,std::string *bytes,std::wstring *error,bool missingAllowed) {
    bytes->clear();
    if(path.empty())return missingAllowed ? true : fail(error,L"No INI file was selected.");
    const DWORD attributes=GetFileAttributesW(path.c_str());
    if(attributes==INVALID_FILE_ATTRIBUTES && missingAllowed && (GetLastError()==ERROR_FILE_NOT_FOUND || GetLastError()==ERROR_PATH_NOT_FOUND))return true;
    return d::readSmallFile(path,bytes,error);
}
std::wstring profilePath(const std::wstring &dataRoot) { return (std::filesystem::path(dataRoot)/L"machine-table-defaults.ini").wstring(); }
bool saveProfile(const std::wstring &dataRoot,const std::string &expected,const std::string &bytes,std::wstring *error) {
    std::vector<Entry> entries;if(!parse(bytes,&entries,error) || !validatePreferences(entries,error))return false;
    std::string current;const auto path=profilePath(dataRoot);
    if(!read(path,&current,error))return false;
    if(current!=expected)return fail(error,L"Saved machine preferences changed elsewhere. Reopen Table Setup before saving.");
    return d::writeReplacement(path,bytes,error);
}
bool isViewPreference(const Entry &e) {
    const auto s=d::lower(e.section),k=d::lower(e.key);
    return (s=="tableoverride" && (k.rfind("viewdt",0)==0 || k.rfind("viewcab",0)==0 || k.rfind("viewfss",0)==0)) ||
        ((s=="scoreview" || s=="backglass" || s=="topper") && k.rfind(s,0)==0);
}
bool withoutViewPreferences(const std::string &bytes,std::string *result,std::wstring *error) {
    std::vector<Entry> entries;if(!parse(bytes,&entries,error))return false;
    *result=bytes;
    for(const auto &e:entries)if(isViewPreference(e))erase(*result,d::locate(*result,e.section,e.key));
    return true;
}
std::string captureViewSettings(const std::string &bytes) {
    // Import only portable view/window preferences, never ROM IDs, save paths,
    // table-specific plugin options, custom mechanics, or physics overrides.
    std::vector<Entry> entries;std::wstring ignored;std::string result,section;
    if(!parse(bytes,&entries,&ignored))return {};
    for(const auto &e:entries) {
        if(!isViewPreference(e))continue;
        if(section!=e.section) { if(!result.empty())result+="\r\n";section=e.section;result+="["+section+"]\r\n"; }
        result+=e.key+" = "+e.value+"\r\n";
    }
    return result;
}
Plan preview(const std::string &table,const std::string &global,const std::vector<Entry> &entries) {
    Plan plan{table,table,global,{}};
    for(const auto &e:entries) {
        const auto old=d::locate(plan.after,e.section,e.key), inherited=d::locate(global,e.section,e.key);
        const bool contextual=d::lower(e.section)=="tableoverride";
        const bool useGlobal=!contextual && inherited.keyStart!=std::string::npos && inherited.rawValue==e.value;
        const std::string name="["+e.section+"] "+e.key;
        if(useGlobal) {
            erase(plan.after,old);
            plan.changes.push_back(name+": inherit global ("+e.value+")"+(old.keyStart!=std::string::npos ? "; remove table override" : "; no table write"));
        } else {
            if(old.rawValue!=e.value || old.keyStart==std::string::npos || old.keyLines.size()!=1)put(plan.after,e);
            plan.changes.push_back(name+": "+(old.keyStart!=std::string::npos ? old.rawValue : "(not set)")+" -> "+e.value+
                (inherited.keyStart!=std::string::npos && !contextual ? "; overrides global ("+inherited.rawValue+")" : "; table setting"));
        }
    }
    return plan;
}
bool apply(const std::wstring &path,const std::wstring &globalPath,const Plan &plan,std::wstring *backup,std::wstring *error) {
    std::error_code ec;
    if (!globalPath.empty() && std::filesystem::equivalent(path,globalPath,ec))
        return fail(error,L"Table Setup cannot change the global VPX INI.");
    std::string current,global;
    if(!read(path,&current,error,false) || !read(globalPath,&global,error))return false;
    if(current!=plan.before || global!=plan.global)return fail(error,L"The table or global INI changed after the preview. Review the changes again.");
    backup->clear();if(plan.after==plan.before)return true;
    *backup=path+L".kiki-machine-"+std::to_wstring(GetTickCount64())+L".bak";
    if(!CopyFileW(path.c_str(),backup->c_str(),TRUE))return fail(error,L"Could not preserve the original INI; no changes were applied.");
    return d::writeReplacement(path,plan.after,error);
}
bool starter(const std::wstring &dataRoot,const std::wstring &globalPath,const std::wstring &machine,bool automatic,std::string *bytes,std::wstring *error,companion_files::LayoutFormat format) {
    std::string global,preferences; if(!read(globalPath,&global,error))return false;
    *bytes=companion_files::starterIniFor(format);
    if (format == companion_files::LayoutFormat::Nixie) {
        // Preserve legacy global enable/layout choices while the global Nixie
        // section is still awaiting its own reviewed migration.
        std::vector<Entry> inherited;
        if (!parse(companion_files::iniSection(companion_files::addNixieSettings(global), "plugin.nixie"), &inherited, error)) return false;
        for (const auto &entry : inherited)
            if (d::lower(entry.section) == "plugin.nixie") put(*bytes, entry);
    }
    std::vector<Entry> defaults; if(!parse(*bytes,&defaults,error))return false;
    for(const auto &e:defaults) {
        const auto inherited=d::locate(global,e.section,e.key);
        if(inherited.keyStart!=std::string::npos || (machine==L"cabinet" && e.section=="ScoreView" && e.key=="ScoreViewOutput"))erase(*bytes,d::locate(*bytes,e.section,e.key));
    }
    if(automatic) {
        if(!read(profilePath(dataRoot),&preferences,error))return false;
        std::vector<Entry> entries;if(!parse(preferences,&entries,error) || !validatePreferences(entries,error))return false;
        *bytes=preview(*bytes,global,entries).after;
    }
    return true;
}
}

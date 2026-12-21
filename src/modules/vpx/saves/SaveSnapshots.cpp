#include "../../runtime/packages/SystemDefinitions.h"
#include <cwctype>
#include <cctype>
#include "SaveSnapshots.h"
#include "../../../core/Json.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#ifdef KIKI_SAVE_SNAPSHOT_TEST_HOOKS
#include <cstdio>
#endif

namespace kiki::native::save_snapshots {
namespace {
namespace fs = std::filesystem;
fs::path nativePath(const fs::path& path) {
    if(path.wstring().rfind(L"\\\\?\\",0)==0) return fs::path(path).make_preferred();
    auto text=fs::absolute(path).lexically_normal().make_preferred().wstring();
    if(text.rfind(L"\\\\",0)==0) return fs::path(L"\\\\?\\UNC\\"+text.substr(2));
    return fs::path(L"\\\\?\\"+text);
}
std::string utf8(const fs::path& path) {
    auto text=path.wstring();
    if(text.rfind(L"\\\\?\\UNC\\",0)==0) text=L"\\\\"+text.substr(8);
    else if(text.rfind(L"\\\\?\\",0)==0) text=text.substr(4);
    const auto bytes = fs::path(text).generic_u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}
constexpr std::uintmax_t maximumBytes = 256ull * 1024 * 1024;
constexpr size_t maximumFiles = 20000;
struct Failure { std::wstring message; };
void require(bool ok, const wchar_t* message) { if (!ok) throw Failure{message}; }
fs::path fromUtf8(const std::string& text) {
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    require(size > 0, L"Invalid UTF-8 in save metadata.");
    std::wstring wide(size, L'\0');
    require(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), size) == size,
            L"Invalid UTF-8 in save metadata.");
    return fs::path(wide).make_preferred();
}
fs::path relativePath(const fs::path& path,const fs::path& root) {
    // MinGW's lexical operations do not recognize the extended Windows root.
    // Strip that transport prefix for lexical comparison only, never for I/O.
    auto relative=fromUtf8(utf8(path)).lexically_relative(fromUtf8(utf8(root)));
    require(!relative.empty() && !relative.is_absolute() && *relative.begin()!=L"..",L"Invalid snapshot-relative path.");
    return relative;
}
void safePath(const fs::path& path) {
    for (auto p = nativePath(path); !p.empty(); p = p.parent_path()) {
        const DWORD attributes = GetFileAttributesW(p.c_str());
        require(attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_REPARSE_POINT),
                L"Save recovery does not follow links or junctions.");
        if (p == p.parent_path()) break;
    }
}
struct Lock {
    HANDLE handle = INVALID_HANDLE_VALUE;
    explicit Lock(const fs::path& state) {
        safePath(state);
        require(fs::is_directory(state), L"The existing save directory is missing.");
        const auto path = state / L".kiki-runtime.lock";
        safePath(path);
        handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        OVERLAPPED overlap{};
        if (handle == INVALID_HANDLE_VALUE || !LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                0, MAXDWORD, MAXDWORD, &overlap)) {
            if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
            handle = INVALID_HANDLE_VALUE;
            throw Failure{L"Close the running game before taking or restoring a save snapshot."};
        }
    }
    ~Lock() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};
fs::path store(const fs::path& state) {
    auto path = state.parent_path().parent_path() / L"save-snapshots" / state.filename();
    safePath(path);
    return path;
}
std::wstring lowerPath(const fs::path& path) {
    auto text=path.generic_wstring();
    std::transform(text.begin(),text.end(),text.begin(),[](wchar_t c) { return std::towlower(c); });
    return text;
}
bool excluded(const fs::path& relative) {
    const auto first = lowerPath(*relative.begin());
    if ((first.size() >= 7 && first.compare(first.size()-7,7,L"_recomp") == 0) ||
        (first.size() >= 9 && first.front() == L'.' && first.compare(first.size()-8,8,L"-session") == 0))
        return true;
    static const std::set<std::wstring> names = {L".kiki-runtime.lock",
        L"kiki_share.bin", L"tmp", L"run", L"runs", L"proc", L"sys", L"dev"};
    return names.count(first) || lowerPath(relative) == L"local_ic/scan_request.conf" || lowerPath(relative) == L"local_ic/scan_request.claimed";
}
bool tableExcluded(const fs::path& relative) {
    return excluded(relative) || lowerPath(*relative.begin()) == L"local_ic";
}
std::string read(const fs::path& path) {
    safePath(path);
    if(!fs::is_regular_file(nativePath(path)))
        throw Failure{L"Save metadata is missing or is not a file: " + path.wstring()};
    if(fs::file_size(nativePath(path)) > 8 * 1024 * 1024)
        throw Failure{L"Save metadata exceeds 8 MiB: " + path.wstring()};
    std::ifstream input(nativePath(path), std::ios::binary);
    if(!input.is_open()) throw Failure{L"Could not open save metadata: "+nativePath(path).wstring()};
    std::string result((std::istreambuf_iterator<char>(input)), {});
    require(!input.bad(), L"Could not read save metadata.");
    return result;
}
void write(const fs::path& path, const std::string& bytes) {
    safePath(path);
    HANDLE file = CreateFileW(nativePath(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(file != INVALID_HANDLE_VALUE, L"Could not create snapshot metadata.");
    DWORD count = 0;
    const bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) &&
        count == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    require(ok, L"Could not flush snapshot metadata.");
}
std::string hash(const fs::path& path, std::uint64_t offset = 0, std::uint64_t length = 0) {
    safePath(path);
    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_HASH_HANDLE digest{};
    require(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0, L"SHA-256 is unavailable.");
    if (BCryptCreateHash(algorithm, &digest, nullptr, 0, nullptr, 0, 0)) {
        BCryptCloseAlgorithmProvider(algorithm, 0); throw Failure{L"Could not create SHA-256 digest."};
    }
    std::ifstream input(nativePath(path), std::ios::binary);
    bool ok = input.is_open();
    if (offset) { input.seekg(static_cast<std::streamoff>(offset)); ok = ok && !!input; }
    std::uint64_t remaining = length;
    char buffer[65536];
    while (ok && input && (!length || remaining)) {
        const auto count = length ? std::min<std::uint64_t>(sizeof(buffer), remaining) : sizeof(buffer);
        input.read(buffer, static_cast<std::streamsize>(count));
        if (input.gcount()) ok = BCryptHashData(digest, reinterpret_cast<PUCHAR>(buffer), static_cast<ULONG>(input.gcount()), 0) == 0;
        if (length) remaining -= static_cast<std::uint64_t>(input.gcount());
    }
    unsigned char bytes[32];
    ok = ok && !remaining && !input.bad() && BCryptFinishHash(digest, bytes, sizeof(bytes), 0) == 0;
    BCryptDestroyHash(digest); BCryptCloseAlgorithmProvider(algorithm, 0);
    if(!ok) throw Failure{L"Could not hash a save file: "+nativePath(path).wstring()};
    std::ostringstream text;
    for (auto b : bytes) text << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(b);
    return text.str();
}
using Files = std::map<std::string, std::pair<std::uintmax_t, std::string>>;
// MinGW's recursive iterator can mis-enumerate an empty extended-path folder.
// Enumerate the exact Windows directory, including empty folders, without CRT
// path decomposition or an implicit current-directory fallback.
std::vector<fs::path> children(const fs::path& root) {
    safePath(root);
    std::vector<fs::path> result;
    WIN32_FIND_DATAW data{};
    const auto pattern=nativePath(root)/L"*";
    HANDLE search=FindFirstFileW(pattern.c_str(),&data);
    if(search==INVALID_HANDLE_VALUE) {
        require(GetLastError()==ERROR_FILE_NOT_FOUND,L"Could not enumerate the save directory.");
        return result;
    }
    do {
        if(wcscmp(data.cFileName,L".") && wcscmp(data.cFileName,L"..")) result.push_back(root/data.cFileName);
    } while(FindNextFileW(search,&data));
    const auto error=GetLastError(); FindClose(search);
    require(error==ERROR_NO_MORE_FILES,L"Save directory enumeration failed.");
    return result;
}
bool directory(const fs::path& path) {
    const auto attributes=GetFileAttributesW(nativePath(path).c_str());
    require(attributes!=INVALID_FILE_ATTRIBUTES,L"Could not inspect a save object.");
    return (attributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
}
void walk(const fs::path& root, const fs::path& current, bool filter, bool tableOnly,
          const std::function<void(const fs::path&,const fs::path&,bool)>& visit, unsigned depth=0) {
    require(depth<128,L"Save directory nesting exceeds the snapshot limit.");
    for(const auto& path:children(current)) {
        const auto relative=relativePath(path,root);
        if((filter && excluded(relative)) || (tableOnly && tableExcluded(relative))) continue;
        safePath(path); const bool dir=directory(path); visit(path,relative,dir);
        if(dir) walk(root,path,filter,tableOnly,visit,depth+1);
    }
}
void removeTree(const fs::path& path) {
    safePath(path); if(!fs::exists(path)) return;
    if(directory(path)) {
        for(const auto& child:children(path)) removeTree(child);
        require(RemoveDirectoryW(nativePath(path).c_str())!=0,L"Could not remove a replaced save directory.");
    } else require(DeleteFileW(nativePath(path).c_str())!=0,L"Could not remove a replaced save file.");
}
Files inventory(const fs::path& root, bool filter, bool durable = false, bool tableOnly = false) {
    Files files;
    std::uintmax_t total = 0;
    walk(root,root,filter,tableOnly,[&](const fs::path& path,const fs::path& relative,bool dir) {
        if(dir) return;
        const auto size = fs::file_size(path); total += size;
        require(total <= maximumBytes && files.size() < maximumFiles, L"Save exceeds the snapshot limit (256 MiB / 20,000 files). No launch was started.");
        if (durable) {
            HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            const bool ok = h != INVALID_HANDLE_VALUE && FlushFileBuffers(h);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            require(ok, L"Could not flush the staged save snapshot.");
        }
        files.emplace(utf8(relative), std::make_pair(size, hash(path)));
    });
    return files;
}
void copyState(const fs::path& source, const fs::path& destination, bool filter, bool tableOnly = false) {
    require(fs::create_directory(destination), L"Snapshot staging directory already exists.");
    walk(source,source,filter,tableOnly,[&](const fs::path& path,const fs::path& relative,bool dir) {
        if (dir) fs::create_directories(destination / relative);
        else {
            fs::create_directories((destination / relative).parent_path());
            fs::copy_file(path, destination / relative);
        }
    });
}
std::wstring newId() {
    SYSTEMTIME t{}; GetSystemTime(&t);
    wchar_t id[100];
    swprintf(id, 100, L"%04u%02u%02u-%02u%02u%02u-%03u-%lu-%llu", t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,
        t.wMilliseconds, GetCurrentProcessId(), GetTickCount64());
    return id;
}
void activateSnapshot(const fs::path& source, const fs::path& destination) {
    // Windows can briefly retain a directory handle after its files close.
    // Retry only sharing/access contention; never replace an existing snapshot.
    const auto started=GetTickCount64();
    for (;;) {
        if(MoveFileExW(source.c_str(),destination.c_str(),MOVEFILE_WRITE_THROUGH)) return;
        const DWORD code=GetLastError();
        if((code!=ERROR_ACCESS_DENIED && code!=ERROR_SHARING_VIOLATION) ||
           GetTickCount64()-started>=2000)
            throw fs::filesystem_error("Cannot activate save snapshot",source,destination,
                std::error_code(code,std::system_category()));
        Sleep(50);
    }
}
std::string newGeneration() {
    unsigned char bytes[16];
    require(BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0,
        L"Could not create an achievement rollback generation.");
    std::ostringstream out;
    for(auto byte:bytes) out<<std::hex<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(byte);
    return out.str();
}
void validateState(const fs::path& state, const Identity& identity) {
    require(supported(identity.profile), L"Invalid save profile identity.");
    auto installation=identity.profile;
    std::transform(installation.begin(),installation.end(),installation.begin(),[](wchar_t c){return c==L'/'?L'-':static_cast<wchar_t>(std::towlower(c));});
    // Version spelling is case-sensitive and must not be normalized.
    installation=installation.substr(0,installation.find(L'-')+1)+identity.profile.substr(identity.profile.find(L'/')+1);
    require(read(state / L".kiki-state-v1") == "format=1\ninstallation_id="+utf8(fs::path(installation))+"\n", L"The save installation identity does not match this game and version.");
}
using Json = json::Value;
Json document(const fs::path& path) {
    Json value;
    require(json::parse(read(path), &value, nullptr, 8 * 1024 * 1024) && value.isObject(),
            L"Player backup metadata is invalid. No progress was replaced.");
    return value;
}
std::string field(const Json& value, const char* key) {
    const auto* item = value.find(key);
    require(item && item->isString(), L"Player backup metadata has a missing identity.");
    return item->string();
}
const Json::Array& array(const Json& value, const char* key) {
    const auto* item = value.find(key);
    require(item && item->isArray(), L"Player backup metadata has a missing record list.");
    return item->array();
}
bool uuidValid(const std::string& uuid) {
    if (uuid.size()!=36 || uuid=="00000000-0000-0000-0000-000000000000") return false;
    for (size_t i=0; i<uuid.size(); ++i) {
        if (i==8 || i==13 || i==18 || i==23) { if(uuid[i]!='-') return false; }
        else if (std::string("0123456789abcdef").find(uuid[i])==std::string::npos) return false;
    }
    return true;
}
fs::path reference(const fs::path& state, const wchar_t* name) {
    const auto pointer=state/L"local_ic"/name; safePath(pointer);
    if (!fs::exists(pointer)) return {};
    auto raw=read(pointer);
    const auto first=raw.find_first_not_of(" \t\r\n"), last=raw.find_last_not_of(" \t\r\n");
    require(first!=std::string::npos, L"A shared IC reference is empty.");
    auto path=fromUtf8(raw.substr(first,last-first+1));
    if (!path.is_absolute()) path=state/L"local_ic"/path;
    path=nativePath(path); safePath(path); return path;
}
struct PlayerRoots {
    fs::path identities, achievements, scores;
    std::string game, family;
};
PlayerRoots playerRoots(const fs::path& state) {
    const std::string prefix="format=1\ninstallation_id=";
    const auto marker=read(state/L".kiki-state-v1");
    const auto dash=marker.find('-',prefix.size());
    require(marker.rfind(prefix,0)==0 && dash!=std::string::npos && marker.back()=='\n',L"Missing player game identity.");
    auto game=marker.substr(prefix.size(),dash-prefix.size());
    require(!game.empty() && game.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")==std::string::npos,L"Invalid player game identity.");
    std::transform(game.begin(),game.end(),game.begin(),[](unsigned char c){return static_cast<char>(std::toupper(c));});
    auto family=game;
    for(const std::string suffix:{"_PRO","_PRE","_PREMIUM","_LE"})
        if(family.size()>suffix.size() && family.compare(family.size()-suffix.size(),suffix.size(),suffix)==0) {family.resize(family.size()-suffix.size());break;}
    if(game.size()>8 && game.compare(game.size()-8,8,"_PREMIUM")==0) game=game.substr(0,game.size()-8)+"_PRE";
    return {reference(state,L"player_store.conf"),reference(state,L"achievement_history.conf"),reference(state,L"high_scores.conf"),game,family};
}
Json rootsJson(const PlayerRoots& roots) {
    return Json(Json::Object{{"identities",Json(utf8(roots.identities))},
        {"achievements",Json(utf8(roots.achievements))},{"scores",Json(utf8(roots.scores))}});
}
void sameRoots(const Json& saved, const PlayerRoots& current) {
    require(json::encode(saved)==json::encode(rootsJson(current)),
        L"Shared IC locations changed since this backup. Restore was refused; no other store was selected.");
}
// Match the IC service's per-player locks, including its cross-edition history lock.
struct PlayerLocks {
    std::vector<HANDLE> handles;
    ~PlayerLocks() { for(auto handle:handles) CloseHandle(handle); }
    void acquire(const fs::path& path) {
        safePath(path); fs::create_directories(path.parent_path());
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
            nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        OVERLAPPED overlap{};
        if(h==INVALID_HANDLE_VALUE || !LockFileEx(h,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,MAXDWORD,MAXDWORD,&overlap)) {
            if(h!=INVALID_HANDLE_VALUE) CloseHandle(h);
            throw Failure{L"This player's IC progress is busy. Close games using this player and retry."};
        }
        handles.push_back(h);
    }
    void player(const fs::path& state, const PlayerRoots& roots, const std::string& uuid) {
        acquire(state/L"local_ic"/L"player_data"/(uuid+".data_store.lock"));
        if(!roots.achievements.empty()) acquire(roots.achievements/fromUtf8(roots.family)/(uuid+".lock"));
        if(!roots.scores.empty()) acquire(roots.scores/fromUtf8(roots.game)/(uuid+".lock"));
    }
};
// local_ic is installation-owned. Only these per-player files can be restored.
bool localPlayerFile(const std::string& name, const std::string& uuid) {
    if(name==uuid+".json" || name==uuid+".data_store.json") return true;
    const auto prefix=uuid+".data_store.d/";
    if(name.rfind(prefix,0)!=0) return false;
    const auto leaf=name.substr(prefix.size());
    if(leaf=="default.json") return true;
    return leaf.size()==69 && leaf.substr(64)==".json" &&
        leaf.substr(0,64).find_first_not_of("0123456789abcdef")==std::string::npos;
}
std::set<std::string> localPlayerFiles(const fs::path& state, const std::string& uuid) {
    std::set<std::string> result;
    const auto root=state/L"local_ic"/L"player_data";
    for(const auto& suffix:{".json",".data_store.json"}) {
        const auto path=root/(uuid+suffix); safePath(path);
        if(fs::exists(path)) { require(fs::is_regular_file(path),L"Unsupported player record."); result.insert(uuid+suffix); }
    }
    const auto directory=root/(uuid+".data_store.d"); safePath(directory);
    if(fs::exists(directory)) for(const auto& path:children(directory)) {
        safePath(path); const auto name=utf8(relativePath(path,root));
        // Interrupted IC or recovery writes can leave a staging file. Preserve
        // it as table-snapshot evidence, but never treat it as committed progress.
        const auto restoreSuffix=name.find(".restore-");
        if((name.size()>4 && name.substr(name.size()-4)==".tmp" && localPlayerFile(name.substr(0,name.size()-4),uuid)) ||
            (restoreSuffix!=std::string::npos && localPlayerFile(name.substr(0,restoreSuffix),uuid) &&
             name.size()>restoreSuffix+9 && name.substr(restoreSuffix+9).find_first_not_of("0123456789-")==std::string::npos)) continue;
        require(fs::is_regular_file(path) && localPlayerFile(name,uuid),
            L"An unrecognized player data-store record cannot be scoped safely. It was preserved.");
        result.insert(name);
    }
    return result;
}
fs::path playerDestination(const fs::path& state, const PlayerRoots& roots, const std::string& uuid,
                           const std::string& kind, const std::string& name) {
    require(uuidValid(uuid),L"Invalid player identity.");
    fs::path path;
    if(kind=="local") {
        require(localPlayerFile(name,uuid),L"Invalid player record path.");
        path=state/L"local_ic"/L"player_data"/fromUtf8(name);
    } else if(kind=="achievements" || kind=="scores") {
        const auto root=kind=="achievements"?roots.achievements:roots.scores;
        require(!root.empty() && name==uuid+".json",L"Invalid shared player record path.");
        path=root/fromUtf8(kind=="achievements"?roots.family:roots.game)/fromUtf8(name);
    } else throw Failure{L"Unsupported player restore scope."};
    safePath(path); return path;
}
void validatePlayerRecord(const fs::path& path, const std::string& uuid, const std::string& kind, const PlayerRoots& roots) {
    const auto bytes=read(path);
    require(bytes.size()<262144 && !bytes.empty() && bytes.front()=='{',
        L"Player record exceeds the runtime format or could fall back to cached progress.");
    const auto value=document(path);
    require(field(value,"user_uuid")==uuid,L"A player record has a different owner; restore cannot be scoped safely.");
    if(kind!="local") {
        const auto* schema=value.find("schema");
        require(schema && (schema->numberToken()=="1" || (kind=="achievements" && schema->numberToken()=="2")) && field(value,"game_id")==
            (kind=="achievements"?roots.family:roots.game),L"A shared player record has a different game or schema.");
        if(kind=="achievements") {
            (void)array(value,"achievements"); (void)array(value,"lore");
            if(schema->numberToken()=="2") {
                const auto generation=field(value,"generation");
                require(!generation.empty() && generation.size()<=128 && generation!="." && generation!=".." &&
                    generation.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-")==std::string::npos,
                    L"Invalid achievement rollback generation.");
            }
        }
        else { const auto* score=value.find("score"); std::uint64_t number;
            require(score && score->unsignedInteger(&number),L"Invalid personal-best record."); }
    }
}
std::map<std::string,std::string> knownPlayers(const fs::path& state, const PlayerRoots& roots) {
    std::map<std::string,std::string> players;
    // The shared player file is created only when players are saved. Its
    // configured path can legitimately be absent on a fresh installation.
    const bool identitiesPresent=!roots.identities.empty() && fs::exists(roots.identities);
    const auto identities=identitiesPresent?document(roots.identities):Json();
    if(identitiesPresent) for(const auto& player:array(identities,"players")) {
        auto uuid=field(player,"user_uuid");
        require(uuidValid(uuid),L"A shared player identity is not a canonical lower-case UUID; it cannot be scoped safely.");
        const auto* label=player.find("display_name");
        players[uuid]=label && label->isString() && !label->string().empty()?label->string():uuid;
    }
    std::vector<fs::path> directories{state/L"local_ic"/L"player_data"};
    if(!roots.achievements.empty()) directories.push_back(roots.achievements/fromUtf8(roots.family));
    if(!roots.scores.empty()) directories.push_back(roots.scores/fromUtf8(roots.game));
    for(const auto& directory:directories) {
        safePath(directory); if(!fs::exists(directory)) continue;
        for(const auto& path:children(directory)) {
            safePath(path); const auto leaf=utf8(path.filename());
            if(leaf.size()<36 || !uuidValid(leaf.substr(0,36))) continue;
            const auto uuid=leaf.substr(0,36);
            if(!players.count(uuid)) players[uuid]=uuid;
        }
    }
    require(players.size()<=256,L"Too many player records for a bounded snapshot."); return players;
}
void capturePlayers(const fs::path& state, const fs::path& stage) {
    const auto roots=playerRoots(state);
    const bool identitiesPresent=!roots.identities.empty() && fs::exists(roots.identities);
    const auto players=knownPlayers(state,roots);
    PlayerLocks locks; for(const auto& [uuid,label]:players) locks.player(state,roots,uuid);
    const auto directory=stage/L"players"; fs::create_directory(directory);
    // The shared identity document is evidence, never a restore destination.
    if(identitiesPresent) write(directory/L"identities.json",read(roots.identities));
    Json::Array scopes;
    for(const auto& [uuid,label]:players) {
        Json::Array records;
        auto add=[&](const std::string& kind,const std::string& name) {
            const auto source=playerDestination(state,roots,uuid,kind,name);
            const auto backup=kind+"/"+name;
            bool present=fs::exists(source);
            if(present) {
                validatePlayerRecord(source,uuid,kind,roots);
                const auto before=hash(source); const auto target=directory/fromUtf8(backup);
                fs::create_directories(target.parent_path()); write(target,read(source));
                require(hash(target)==before && hash(source)==before,L"Player progress changed during backup.");
            }
            records.emplace_back(Json::Object{{"kind",Json(kind)},{"name",Json(name)},
                {"backup",Json(backup)},{"present",Json(present)}});
        };
        for(const auto& name:localPlayerFiles(state,uuid)) add("local",name);
        if(!roots.achievements.empty()) add("achievements",uuid+".json");
        if(!roots.scores.empty()) add("scores",uuid+".json");
        scopes.emplace_back(Json::Object{{"uuid",Json(uuid)},{"label",Json(label)},{"records",Json(records)}});
    }
    sameRoots(rootsJson(roots),playerRoots(state));
    require(identitiesPresent==(!roots.identities.empty() && fs::exists(roots.identities)),
        L"The shared player store changed during backup; retry.");
    require(players==knownPlayers(state,roots),L"The player list changed during backup; retry.");
    write(directory/L"index.json",json::encode(Json(Json::Object{{"roots",rootsJson(roots)},{"players",Json(scopes)}})));
}
Snapshot captureLocked(const fs::path& state, const Identity& identity, bool recoveryPoint) {
    if (!recoveryPoint) validateState(state, identity);
    else require(supported(identity.profile), L"Unsupported recovery profile.");
    const auto root = store(state); fs::create_directories(root);
    require(!fs::exists(root / L"restore-pending"), L"An interrupted restore needs recovery before another launch.");
    Snapshot result{newId(), identity.engineName, 0};
    const auto stage = root / (result.id + L".pending");
    fs::create_directory(stage);
    const auto before = inventory(state, true);
    copyState(state, stage / L"state", true);
    const auto after = inventory(stage / L"state", false, true);
    require(before == after && before == inventory(state, true), L"Saves changed during the snapshot; launch was cancelled.");
    if(!recoveryPoint) capturePlayers(state,stage);
    const auto contents=inventory(stage,false,true);
    std::ostringstream manifest;
    manifest << "KIKI-SAVE-SNAPSHOT-2\n" << std::quoted(utf8(nativePath(state))) << '\n'
             << utf8(fs::path(identity.profile)) << '\n' << hash(identity.game, identity.gameOffset, identity.gameBytes) << '\n' << hash(identity.engine) << '\n'
             << std::quoted(utf8(fs::path(identity.engineName))) << '\n';
    for (const auto& [name, entry] : contents) {
        manifest << entry.second << ' ' << entry.first << ' ' << std::quoted(name) << '\n';
        result.bytes += entry.first;
    }
    write(stage / L"manifest", manifest.str());
    if (recoveryPoint) write(stage / L"pinned", "before-restore\n");
    activateSnapshot(stage, root / result.id);
    // Keep the first baseline and ten recent automatic snapshots. Recovery points are pinned.
    std::vector<fs::path> candidates;
    for (const auto& path : children(root))
        if (directory(path) && path.filename().wstring().find_first_not_of(L"0123456789-")==std::wstring::npos &&
            fs::exists(path/L"manifest") && !fs::exists(path/L"pinned")) candidates.push_back(path);
    std::sort(candidates.begin(), candidates.end());
    while (!recoveryPoint && candidates.size() > 11) {
        const auto victim = candidates[1]; safePath(victim);
        (void)inventory(victim, false);
        removeTree(victim); candidates.erase(candidates.begin()+1);
    }
    return result;
}
bool report(std::wstring* error, const std::function<void()>& action) {
    if(error) error->clear();
    try { action(); return true; }
    catch (const Failure& failure) { if(error) *error=failure.message; }
    catch (const std::exception& failure) {
#ifdef KIKI_SAVE_SNAPSHOT_TEST_HOOKS
        std::fprintf(stderr,"Snapshot filesystem diagnostic: %s\n",failure.what());
#else
        (void)failure;
#endif
        if(error) *error=L"Save snapshot I/O failed. Existing saves and recovery evidence have been retained.";
    }
    return false;
}
// Only direct children recorded by our journal may be moved during recovery.
std::set<std::string> names(const fs::path& root, bool filter) {
    std::set<std::string> result;
    for (const auto& path : children(root)) {
        if (filter && tableExcluded(path.filename())) continue;
        safePath(path); result.insert(utf8(path.filename()));
    }
    return result;
}
std::set<std::string> readNames(const fs::path& path) {
    std::istringstream input(read(path));
    std::set<std::string> result;
    std::string name;
    while (input >> std::quoted(name)) {
        require(!name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string::npos && !tableExcluded(fromUtf8(name)), L"Invalid restore journal.");
        result.insert(name);
    }
    require(input.eof(), L"Invalid restore journal.");
    return result;
}
std::string nameText(const std::set<std::string>& entries) {
    std::ostringstream out;
    for (const auto& name : entries) out << std::quoted(name) << '\n';
    return out.str();
}
fs::path verifiedSnapshot(const fs::path& state, const Identity& identity, const std::wstring& id) {
    require(supported(identity.profile),L"Unsupported recovery profile.");
    require(!id.empty() && id.find_first_not_of(L"0123456789-")==std::wstring::npos,L"Invalid snapshot identifier.");
    const auto snapshot=store(state)/id; safePath(snapshot);
    std::istringstream manifest(read(snapshot/L"manifest"));
    std::string magic,owner,profile,gameHash,engineHash,engineName;
    std::getline(manifest,magic); manifest>>std::quoted(owner)>>profile>>gameHash>>engineHash>>std::quoted(engineName);
    require((magic=="KIKI-SAVE-SNAPSHOT-1" || magic=="KIKI-SAVE-SNAPSHOT-2") && owner==utf8(nativePath(state)) &&
        profile==utf8(fs::path(identity.profile)) && gameHash==hash(identity.game, identity.gameOffset, identity.gameBytes),L"Snapshot game or installation is incompatible.");
    Files expected; std::string digest,name; std::uintmax_t size;
    while(manifest>>digest>>size>>std::quoted(name))
        require(expected.emplace(name,std::make_pair(size,digest)).second,L"Duplicate snapshot file.");
    auto actual=inventory(magic=="KIKI-SAVE-SNAPSHOT-1"?snapshot/L"state":snapshot,false);
    if(magic=="KIKI-SAVE-SNAPSHOT-2") { actual.erase("manifest"); actual.erase("pinned"); }
    require(manifest.eof() && !expected.empty() && expected==actual,L"Snapshot verification failed; no saves were replaced.");
    return snapshot;
}
Json playerIndex(const fs::path& snapshot) {
    require(read(snapshot/L"manifest").rfind("KIKI-SAVE-SNAPSHOT-2\n",0)==0,
        L"This older recovery point has no verified scoped player backup.");
    require(fs::exists(snapshot/L"players"/L"index.json"),L"This older or table-only recovery point has no scoped player backup.");
    return document(snapshot/L"players"/L"index.json");
}
std::string fileDigest(const fs::path& path) {
    safePath(path); return fs::exists(path)?hash(path):"absent";
}
void replaceRecord(const fs::path& target, const fs::path& payload, const std::string& digest) {
    safePath(target);
    if(digest=="absent") { fs::remove(target); return; }
    require(hash(payload)==digest,L"Player recovery payload verification failed.");
    fs::create_directories(target.parent_path());
    const auto temporary=target.parent_path()/(target.filename().wstring()+L".restore-"+newId());
    try {
        write(temporary,read(payload));
        require(MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,
            L"Could not replace this player's record. Recovery evidence was retained.");
    } catch(...) {
        std::error_code ignored; fs::remove(temporary,ignored); throw;
    }
}
struct PlayerChange {
    fs::path destination, previous, next;
    std::string before, after;
};
std::vector<PlayerChange> playerChanges(const fs::path& state, const fs::path& pending, const Json& journal) {
    require(field(journal,"owner")==utf8(nativePath(state)),L"Player journal belongs to another installation.");
    const auto uuid=field(journal,"uuid"); require(uuidValid(uuid),L"Invalid player journal identity.");
    const auto roots=playerRoots(state); const auto* savedRoots=journal.find("roots");
    require(savedRoots,L"Player journal has no shared locations."); sameRoots(*savedRoots,roots);
    std::vector<PlayerChange> changes; std::set<fs::path> destinations;
    for(const auto& record:array(journal,"records")) {
        const auto kind=field(record,"kind"), name=field(record,"name");
        const auto target=playerDestination(state,roots,uuid,kind,name);
        require(destinations.insert(target).second,L"Duplicate player restore record.");
        const auto slot=std::to_wstring(changes.size());
        PlayerChange change{target,pending/L"previous"/slot,pending/L"next"/slot,field(record,"before"),field(record,"after")};
        require(fileDigest(change.previous)==change.before && fileDigest(change.next)==change.after,
            L"Player recovery journal or payload was damaged. No further progress was replaced.");
        changes.push_back(change);
    }
    return changes;
}
void recoverPlayerLocked(const fs::path& state, const fs::path& pending) {
    require(read(pending/L"journal.sha256")==hash(pending/L"journal.json"),L"Player recovery journal integrity check failed.");
    const auto journal=document(pending/L"journal.json");
    const auto changes=playerChanges(state,pending,journal);
    PlayerLocks locks; locks.player(state,playerRoots(state),field(journal,"uuid"));
    if(!fs::exists(pending/L"committed")) {
        // Never rewind progress written by a different process after interruption.
        // Check every record before rolling any of them back.
        for(const auto& change:changes) {
            const auto current=fileDigest(change.destination);
            require(current==change.before || current==change.after,
                L"Player progress changed after interrupted recovery. Automatic rollback stopped; recovery copies are retained.");
        }
        for(const auto& change:changes)
            if(fileDigest(change.destination)!=change.before) replaceRecord(change.destination,change.previous,change.before);
    }
}
std::string treeFingerprint(const fs::path& path) {
    safePath(path);
    if(!fs::exists(path)) return "absent";
    if(!directory(path)) return "file:"+hash(path);
    std::ostringstream result; result<<"directory\n";
    walk(path,path,false,false,[&](const fs::path& item,const fs::path& relative,bool dir) {
        result<<std::quoted(utf8(relative))<<' '<<(dir?"directory":hash(item))<<'\n';
    });
    // Enumeration order is not guaranteed. Compare a stable collection.
    std::istringstream input(result.str()); std::string line; std::set<std::string> lines;
    while(std::getline(input,line)) lines.insert(line);
    std::ostringstream sorted; for(const auto& entry:lines) sorted<<entry<<'\n';
    return sorted.str();
}
void verifyTableRecovery(const fs::path& state,const fs::path& pending,
                         const std::set<std::string>& original,const std::set<std::string>& target) {
    require(fs::exists(pending/L"table-journal.json") && fs::exists(pending/L"journal.sha256"),
        L"This older interrupted table restore has no conflict-safe journal. Recovery copies were retained for review.");
    require(read(pending/L"journal.sha256")==hash(pending/L"table-journal.json"),L"Table recovery journal integrity check failed.");
    const auto journal=document(pending/L"table-journal.json");
    std::set<std::string> expected=original,seen; expected.insert(target.begin(),target.end());
    for(const auto& record:array(journal,"records")) {
        const auto name=field(record,"name");
        require(expected.count(name) && seen.insert(name).second && !tableExcluded(fromUtf8(name)),L"Invalid table recovery scope.");
        const auto before=field(record,"before"),after=field(record,"after");
        const auto previous=treeFingerprint(pending/L"previous"/fromUtf8(name));
        const auto next=treeFingerprint(pending/L"next"/fromUtf8(name));
        const auto current=treeFingerprint(state/fromUtf8(name));
        require((!original.count(name))==(before=="absent") && (!target.count(name))==(after=="absent"),L"Invalid table journal presence.");
        require((previous=="absent" || previous==before) && (next=="absent" || next==after),
            L"Table recovery copies changed. No further saves were replaced.");
        require(original.count(name) && previous=="absent" ? current==before : current==after || current=="absent",
            L"Table saves changed after interrupted recovery. Automatic rollback stopped; recovery copies are retained.");
    }
    require(seen==expected,L"Incomplete table recovery journal.");
}
void recoverLocked(const fs::path& state) {
    const auto pending = store(state) / L"restore-pending";
    if (!fs::exists(pending)) return;
    safePath(pending);
    if (!fs::exists(pending / L"started")) {
        activateSnapshot(pending, store(state) / (newId() + L".abandoned"));
        return;
    }
    require(read(pending/L"owner") == utf8(nativePath(state)), L"Restore journal belongs to another save directory.");
    if(fs::exists(pending/L"player-restore")) {
        recoverPlayerLocked(state,pending);
        activateSnapshot(pending,store(state)/(newId()+L".recovered"));
        return;
    }
    if (!fs::exists(pending/L"committed")) {
        const auto original = readNames(pending/L"original");
        const auto target = readNames(pending/L"target");
        verifyTableRecovery(state,pending,original,target);
        for (const auto& name : target) {
            if (original.count(name)) continue;
            const auto current = state / fromUtf8(name);
            safePath(current);
            removeTree(current);
        }
        for (const auto& name : original) {
            const auto previous = pending / L"previous" / fromUtf8(name);
            if (!fs::exists(previous)) continue;
            const auto current = state / fromUtf8(name);
            safePath(previous);
            safePath(current);
            removeTree(current);
            fs::rename(previous, current);
        }
    }
    activateSnapshot(pending, store(state)/(newId()+L".recovered"));
}
}
#ifdef KIKI_SAVE_SNAPSHOT_TEST_HOOKS
bool testActivateSnapshot(const fs::path& source,const fs::path& destination,std::wstring* error) {
    return report(error,[&]{activateSnapshot(nativePath(source),nativePath(destination));});
}
#endif
bool supported(const std::wstring& profile) {
    // This snapshot format validates Stern's .kiki-state-v1 and shared IC
    // metadata under its runtime lock. Independent systems own different save
    // formats and leases; accepting their profile syntax did not add support.
    const auto current = kiki::native::systems::definitions();
    for (const auto &[id, entry] : current->systems)
        if (profile.rfind(entry->label("prefix"),0)==0) return false;
    if (current->registration && profile.rfind(current->registration->label("gameId")+L"/",0)==0) return false;
    const auto slash=profile.find(L'/');
    return slash!=std::wstring::npos && slash>0 && slash+1<profile.size() &&
        profile.substr(0,slash).find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==std::wstring::npos &&
        profile.substr(slash+1).find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-")==std::wstring::npos;
}
bool directLaunchAllowed(const fs::path& inputState, std::wstring* error) {
    return report(error, [&] {
        require(!inputState.empty(), L"The game's save location could not be resolved.");
        const auto state=nativePath(inputState);
        safePath(state);
        require(!fs::exists(store(state)/L"restore-pending"),
            L"An interrupted save restore must be recovered before launching, including directly in VPX.");
        if(fs::exists(state)) { Lock lock(state); }
    });
}
bool capture(const fs::path& inputState, const Identity& identity, Snapshot* result, std::wstring* error) {
    return report(error, [&] {
        require(supported(identity.profile), L"This game's native save format does not use Stern recovery snapshots.");
        const auto state=nativePath(inputState);
        Lock lock(state);
        auto saved = captureLocked(state, identity, false);
        if (result) *result = saved;
    });
}
std::vector<Snapshot> list(const fs::path& inputState, std::wstring* error) {
    std::vector<Snapshot> result;
    report(error, [&] {
        const auto state=nativePath(inputState);
        const auto root = store(state);
        if (!fs::exists(root)) return;
        for (const auto& path : children(root)) {
            safePath(path);
            if(!directory(path) || !fs::is_regular_file(path/L"manifest"))continue;
            const auto id=path.filename().wstring();
            if(id.find(L'.')!=std::wstring::npos)continue;
            Snapshot item{id,id,0};
            for (const auto& [name, file] : inventory(path, false)) item.bytes += file.first;
            result.push_back(item);
        }
        std::sort(result.begin(),result.end(),[](const Snapshot&a,const Snapshot&b){return a.id>b.id;});
    });
    return result;
}
bool recover(const fs::path& inputState, std::wstring* error) {
    return report(error, [&] { const auto state=nativePath(inputState); Lock lock(state); recoverLocked(state); });
}
bool restore(const fs::path& inputState, const Identity& identity, const std::wstring& id, std::wstring* error) {
    return report(error,[&]{
        const auto state=nativePath(inputState);
        Lock lock(state); recoverLocked(state);
        const auto snapshot=verifiedSnapshot(state,identity,id);
        const auto expected=inventory(snapshot/L"state",false,false,true);
        captureLocked(state,identity,true);
        const auto pending=store(state)/L"restore-pending"; fs::create_directory(pending);
        copyState(snapshot/L"state",pending/L"next",false,true);
        require(expected==inventory(pending/L"next",false,true),L"Restore staging verification failed.");
        fs::create_directory(pending/L"previous");
        write(pending/L"owner",utf8(nativePath(state)));
        const auto original=names(state,true), target=names(pending/L"next",false);
        write(pending/L"original",nameText(original)); write(pending/L"target",nameText(target));
        auto all=original; all.insert(target.begin(),target.end()); Json::Array records;
        for(const auto& name:all) records.emplace_back(Json::Object{{"name",Json(name)},
            {"before",Json(treeFingerprint(state/fromUtf8(name)))},
            {"after",Json(treeFingerprint(pending/L"next"/fromUtf8(name)))}});
        write(pending/L"table-journal.json",json::encode(Json(Json::Object{{"records",Json(records)}})));
        write(pending/L"journal.sha256",hash(pending/L"table-journal.json"));
        write(pending/L"started","1\n");
        try {
            for(const auto& name:original) {
                fs::rename(state/fromUtf8(name),pending/L"previous"/fromUtf8(name));
#ifdef KIKI_SAVE_SNAPSHOT_TEST_HOOKS
                if(GetEnvironmentVariableW(L"KIKI_TEST_INTERRUPT_TABLE_RESTORE",nullptr,0)) ExitProcess(91);
#endif
            }
            for(const auto& name:target) fs::rename(pending/L"next"/fromUtf8(name),state/fromUtf8(name));
            require(expected==inventory(state,true,false,true),L"Restored state verification failed.");
            write(pending/L"committed","1\n"); recoverLocked(state);
        } catch(...) { recoverLocked(state); throw; }
    });
}
std::vector<PlayerScope> players(const fs::path& inputState, const Identity& identity,
                                const std::wstring& id, std::wstring* error) {
    std::vector<PlayerScope> result;
    report(error,[&]{
        const auto state=nativePath(inputState);
        Lock lock(state);
        const auto index=playerIndex(verifiedSnapshot(state,identity,id));
        const auto* roots=index.find("roots"); require(roots,L"Player backup has no shared locations.");
        sameRoots(*roots,playerRoots(state));
        for(const auto& player:array(index,"players")) {
            const auto uuid=field(player,"uuid"); require(uuidValid(uuid),L"Invalid player backup identity.");
            result.push_back({uuid,fromUtf8(field(player,"label")).wstring()+L" — "+fromUtf8(uuid).wstring()});
        }
    });
    return result;
}
bool restorePlayer(const fs::path& inputState, const Identity& identity, const std::wstring& id,
                   const std::string& uuid, std::wstring* error) {
    return report(error,[&]{
        const auto state=nativePath(inputState);
        Lock stateLock(state); recoverLocked(state); validateState(state,identity);
        const auto snapshot=verifiedSnapshot(state,identity,id);
        const auto index=playerIndex(snapshot);
        const auto roots=playerRoots(state); const auto* savedRoots=index.find("roots");
        require(savedRoots,L"Player backup has no shared locations."); sameRoots(*savedRoots,roots);
        require(uuidValid(uuid),L"Invalid player identity.");
        const Json* selected=nullptr;
        for(const auto& player:array(index,"players")) if(field(player,"uuid")==uuid) {
            require(!selected,L"Duplicate player backup identity."); selected=&player;
        }
        require(selected,L"This snapshot does not contain the selected player.");
        const auto pending=store(state)/L"restore-pending";
        {
            PlayerLocks locks; locks.player(state,roots,uuid);
            // Include only current local records of this player, so records created
            // after the snapshot are removed without touching another player.
            std::map<std::pair<std::string,std::string>,fs::path> payloads;
            for(const auto& name:localPlayerFiles(state,uuid)) payloads[{"local",name}]=fs::path();
            payloads.emplace(std::make_pair("local",uuid+".json"),fs::path());
            std::set<std::pair<std::string,std::string>> seen;
            for(const auto& record:array(*selected,"records")) {
                const auto kind=field(record,"kind"), name=field(record,"name");
                (void)playerDestination(state,roots,uuid,kind,name);
                require(seen.insert({kind,name}).second,L"Duplicate player snapshot record.");
                const auto expected=kind+"/"+name;
                require(field(record,"backup")==expected,L"Invalid player backup path.");
                const auto* present=record.find("present"); require(present && present->isBoolean(),L"Invalid player backup presence.");
                fs::path source;
                if(present->boolean()) {
                    source=snapshot/L"players"/fromUtf8(expected); validatePlayerRecord(source,uuid,kind,roots);
                }
                payloads[{kind,name}]=source;
            }
            require(roots.achievements.empty() || seen.count({"achievements",uuid+".json"}),L"Missing achievement backup record.");
            require(roots.scores.empty() || seen.count({"scores",uuid+".json"}),L"Missing personal-best backup record.");
            require(fs::create_directory(pending),L"A pending restore already exists.");
            fs::create_directory(pending/L"previous"); fs::create_directory(pending/L"next");
            Json::Array records;
            const auto generation=newGeneration();
            for(const auto& [key,source]:payloads) {
                const auto destination=playerDestination(state,roots,uuid,key.first,key.second);
                const auto slot=std::to_wstring(records.size()); const auto before=fileDigest(destination);
                if(before!="absent") write(pending/L"previous"/slot,read(destination));
                const auto next=pending/L"next"/slot;
                if(key.first=="achievements") {
                    // Absence is an empty fenced ledger, never deletion: another
                    // installation may still hold pre-rollback completed awards.
                    auto object=source.empty()?Json::Object{{"user_uuid",Json(uuid)},
                        {"game_id",Json(roots.family)},{"achievements",Json(Json::Array{})},
                        {"lore",Json(Json::Array{})}}:document(source).object();
                    object["schema"]=Json(json::Number{"2"}); object["generation"]=Json(generation);
                    write(next,json::encode(Json(object)));
                } else if(key.first=="local" && key.second==uuid+".json") {
                    // An explicit empty committed record suppresses the global
                    // auth-cache fallback without changing any other identity.
                    auto object=source.empty()?Json::Object{{"schema",Json(json::Number{"1"})},
                        {"user_uuid",Json(uuid)},{"property_checksum",Json(std::string("offline-empty"))},
                        {"persistent_player_data",Json(Json::Object{})},{"properties",Json(Json::Object{})},
                        {"achievements",Json(Json::Array{})}}:document(source).object();
                    if(!roots.achievements.empty()) {
                        const auto history=payloads.at({"achievements",uuid+".json"});
                        const auto saved=history.empty()?Json():document(history);
                        const auto* schema=saved.find("schema");
                        const auto localGeneration=object.find("achievement_history_generation");
                        const bool stale=schema && schema->numberToken()=="2" &&
                            (localGeneration==object.end() || !localGeneration->second.isString() ||
                             localGeneration->second.string()!=field(saved,"generation"));
                        auto awards=object.find("achievements");
                        if(awards!=object.end()) {
                            require(awards->second.isArray(),L"Invalid local achievement backup.");
                            Json::Array partial;
                            if(!stale) for(const auto& award:awards->second.array()) {
                                const auto* complete=award.find("completed");
                                if(!complete || !complete->isBoolean() || !complete->boolean()) partial.push_back(award);
                            }
                            // Shared backup history is authoritative for completions.
                            // Do not bless stale local evidence with the new generation.
                            awards->second=Json(partial);
                        }
                        object["achievement_history_generation"]=Json(generation);
                    }
                    write(next,json::encode(Json(object)));
                } else if(!source.empty()) write(next,read(source));
                if(fs::exists(next)) validatePlayerRecord(next,uuid,key.first,roots);
                records.emplace_back(Json::Object{{"kind",Json(key.first)},{"name",Json(key.second)},
                    {"before",Json(before)},{"after",Json(fileDigest(next))}});
            }
            const Json journal(Json::Object{{"owner",Json(utf8(nativePath(state)))},{"uuid",Json(uuid)},
                {"roots",rootsJson(roots)},{"records",Json(records)}});
            write(pending/L"journal.json",json::encode(journal));
            write(pending/L"journal.sha256",hash(pending/L"journal.json"));
            write(pending/L"owner",utf8(nativePath(state))); write(pending/L"player-restore","1\n");
            const auto changes=playerChanges(state,pending,journal);
            for(const auto& change:changes) require(fileDigest(change.destination)==change.before,L"Player progress changed during restore staging.");
            write(pending/L"started","1\n");
            // On failure the durable journal blocks launches. Explicit recovery
            // reacquires the same locks and refuses to overwrite newer progress.
            for(const auto& change:changes) {
                replaceRecord(change.destination,change.next,change.after);
#ifdef KIKI_SAVE_SNAPSHOT_TEST_HOOKS
                if(GetEnvironmentVariableW(L"KIKI_TEST_INTERRUPT_PLAYER_RESTORE",nullptr,0)) ExitProcess(91);
#endif
            }
            for(const auto& change:changes) require(fileDigest(change.destination)==change.after,L"Restored player record verification failed.");
            write(pending/L"committed","1\n");
        }
        recoverLocked(state);
    });
}
}

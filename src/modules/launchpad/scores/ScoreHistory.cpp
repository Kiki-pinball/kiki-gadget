#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ScoreHistory.h"
#include "ScoreModel.h"
#include "ScoreMachineCatalog.h"
#include "core/Json.h"
#include "platform/windows/RecordedTime.h"
#include "platform/windows/PortableEnvironment.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <set>

namespace kiki::native::scores {
namespace {
namespace fs = std::filesystem;
using json::Value;
std::string text(const Value &v, const char *key) {
    const auto *item = v.find(key);
    return item && item->isString() ? item->string() : std::string();
}
bool playerId(const std::string &id) {
    if (id.size() != 36 || id == "00000000-0000-0000-0000-000000000000") return false;
    for (size_t i=0;i<id.size();++i)
        if (i==8 || i==13 || i==18 || i==23) { if (id[i]!='-') return false; }
        else if (!((id[i]>='0' && id[i]<='9') || (id[i]>='a' && id[i]<='f'))) return false;
    return true;
}
bool identifier(const std::string &id) {
    return !id.empty() && id.size() <= 100 && std::all_of(id.begin(),id.end(),[](char c) {
        return (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_';
    });
}
std::string digest(const std::string &bytes) {
    BCRYPT_ALG_HANDLE algorithm=nullptr; BCRYPT_HASH_HANDLE hash=nullptr;
    unsigned char result[32]{};
    bool ok=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
    if(ok) ok=BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0)>=0;
    if(ok) ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(const_cast<char *>(bytes.data())),static_cast<ULONG>(bytes.size()),0)>=0;
    if(ok) ok=BCryptFinishHash(hash,result,sizeof(result),0)>=0;
    if(hash) BCryptDestroyHash(hash);
    if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
    if(!ok) return {};
    std::string out; const char *hex="0123456789abcdef";
    for(auto byte:result) {out+=hex[byte>>4];out+=hex[byte&15];}
    return out;
}
uint64_t timestamp(const std::string &iso) {
    if(iso.size()!=20 || iso[4]!='-' || iso[7]!='-' || iso[10]!='T' || iso[13]!=':' || iso[16]!=':' || iso[19]!='Z') return 0;
    for(size_t i=0;i<iso.size();++i)
        if(i!=4 && i!=7 && i!=10 && i!=13 && i!=16 && i!=19 && (iso[i]<'0' || iso[i]>'9')) return 0;
    const auto number=[&](size_t start,size_t count){return static_cast<WORD>(std::stoi(iso.substr(start,count)));};
    SYSTEMTIME utc{};utc.wYear=number(0,4);utc.wMonth=number(5,2);utc.wDay=number(8,2);
    utc.wHour=number(11,2);utc.wMinute=number(14,2);utc.wSecond=number(17,2);
    FILETIME file{};SYSTEMTIME roundtrip{};
    if(!SystemTimeToFileTime(&utc,&file) || !FileTimeToSystemTime(&file,&roundtrip) ||
       roundtrip.wMonth!=utc.wMonth || roundtrip.wDay!=utc.wDay) return 0;
    ULARGE_INTEGER ticks{};ticks.LowPart=file.dwLowDateTime;ticks.HighPart=file.dwHighDateTime;
    if(ticks.QuadPart<=116444736000000000ULL) return 0;
    return (ticks.QuadPart-116444736000000000ULL)/10000000ULL;
}
bool unsignedScore(const Value *value, uint64_t *number) {
    if(!value) return false;
    if(value->isNumber()) return value->unsignedInteger(number);
    if(!value->isString() || value->string().empty()) return false;
    const auto &s=value->string();const auto parsed=std::from_chars(s.data(),s.data()+s.size(),*number);
    return parsed.ec==std::errc() && parsed.ptr==s.data()+s.size();
}
bool valid(const HistoryEntry &e) {
    return e.id.size()==64 && e.id.find_first_not_of("0123456789abcdef")==std::string::npos &&
        identifier(e.game) && (e.model=="PRO" || e.model=="PRE" || e.model=="LE") &&
        playerId(e.player) && e.playedUnix>0 && e.playedUnix<=253402300799ULL &&
        e.version.size()<=128 && e.location=="Local play";
}
bool decode(const std::string &bytes, HistoryEntry *entry) {
    Value v;uint64_t schema=0;
    if(!json::parse(bytes,&v) || !v.find("schema") || !v.find("schema")->unsignedInteger(&schema) || schema!=1) return false;
    *entry={text(v,"id"),text(v,"game"),text(v,"model"),text(v,"version"),text(v,"player"),text(v,"location")};
    if(const auto *aliases=v.find("legacy_ids")) {
        if(!aliases->isArray() || aliases->array().size()>8)return false;
        for(const auto &alias:aliases->array()) {
            if(!alias.isString() || alias.string().size()!=64 || alias.string().find_first_not_of("0123456789abcdef")!=std::string::npos)return false;
            entry->legacyIds.push_back(alias.string());
        }
    }
    entry->eligible=v.find("score_eligible") && v.find("score_eligible")->isBoolean() && v.find("score_eligible")->boolean();
    return unsignedScore(v.find("score"),&entry->score) && unsignedScore(v.find("played_unix"),&entry->playedUnix) && valid(*entry);
}
bool save(const fs::path &root, const HistoryEntry &entry) {
    if(!valid(entry)) return false;
    const auto directory=root/entry.player/entry.game;
    std::error_code ec;fs::create_directories(directory,ec);if(ec) return false;
    const auto path=directory/(entry.id+".json");
    const auto existingValid=[&] {
        const auto size=fs::file_size(path,ec);
        if(ec || size>8192) return false;
        std::ifstream existing(path,std::ios::binary);
        std::string previous((std::istreambuf_iterator<char>(existing)),{});
        HistoryEntry saved;
        return decode(previous,&saved) && saved.id==entry.id && saved.player==entry.player && saved.game==entry.game;
    };
    if(fs::exists(path,ec)) return existingValid();
    if(ec) return false;
    // Create-new publication makes repeat scans and simultaneous readers harmless.
    // A first result wins; later retries cannot rewrite a completed game.
    const auto temporary=directory/(entry.id+"."+std::to_string(GetCurrentProcessId())+"."+std::to_string(GetCurrentThreadId())+".tmp");
    const auto bytes=encodeScoreEntry(entry);
    HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    DWORD written=0;
    bool ok=WriteFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr) && written==bytes.size();
    if(ok) ok=FlushFileBuffers(file)!=FALSE;
    CloseHandle(file);
    if(ok && !MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH)) {
        const auto error=GetLastError();ok=error==ERROR_ALREADY_EXISTS || error==ERROR_FILE_EXISTS;
        if(ok) ok=existingValid();
    }
    fs::remove(temporary,ec);return ok;
}
} // namespace

static std::vector<HistoryEntry> parseEvent(const std::string &line,const std::string &profile,bool community,bool *unresolved=nullptr) {
    if(unresolved)*unresolved=false;
    Value event,body;std::vector<HistoryEntry> result;
    if(!json::parse(line,&event) || text(event,"kind")!="session_end" ||
       !json::parse(text(event,"payload"),&body)) return result;
    const auto *eligible=event.find("score_eligible");
    // Early runtimes did not record launch provenance. Recover their completed
    // standard games for the community, while honoring every explicit exclusion.
    // Personal bests continue to require positively recorded play eligibility.
    if(eligible ? !eligible->isBoolean() || !eligible->boolean() : !community) return result;
    const auto when=timestamp(text(event,"time"));if(!when) return result;
    const auto slash=profile.find('/');std::string game=profile.substr(0,slash);
    std::transform(game.begin(),game.end(),game.begin(),[](unsigned char c){return static_cast<char>(std::toupper(c));});
    const auto suffix=game.rfind('_');
    auto model=suffix==std::string::npos?std::string():game.substr(suffix+1);if(model=="PREMIUM") model="PRE";
    if(suffix!=std::string::npos)game.resize(suffix);
    const bool legacyValid=identifier(game) && (model=="PRO" || model=="PRE" || model=="LE");
    auto legacyVersion=text(body,"game_version");if(legacyVersion.empty() && slash!=std::string::npos)legacyVersion=profile.substr(slash+1);
    const auto legacyGame=game,legacyModel=model;
    const auto *settings=body.find("game_settings");
    const auto title=settings?text(*settings,"game_title_code"):std::string();
    const auto number=settings?text(*settings,"game_number"):std::string();
    bool resolved=legacyValid;
    if(!title.empty() || !number.empty()) {
        resolved=false;
        for(const auto &machine:scoreMachines)if(title==machine.title && number==machine.number) {
            game=machine.game;model=machine.model;resolved=true;break;
        }
    }
    // An unrecognized machine retains a retry offset for a later catalogue update.
    // Do not guess from the table's name when the game supplies its own identity.
    if(!resolved) {
        const auto *final=body.find("final");
        if(unresolved && final && final->isArray())for(const auto &slot:final->array()) {
            const auto *abort=slot.find("abort");uint64_t score=0;
            if(abort && abort->isBoolean() && !abort->boolean() && text(slot,"leaderboard")=="sys_standard" &&
               unsignedScore(slot.find("score"),&score))*unresolved=true;
        }
        return result;
    }
    auto version=settings?text(*settings,"game_version"):std::string();
    if(version.empty())version=legacyVersion;
    if(version.size()>128 || (community && (game.size()>80 || std::any_of(version.begin(),version.end(),
        [](unsigned char c){return c<32;})))) return result;
    const auto *final=body.find("final");if(!final || !final->isArray()) return result;
    const auto session=text(body,"session_uuid");
    size_t index=0;
    for(const auto &score:final->array()) {
        const auto ordinal=index++;
        const auto *aborted=score.find("abort");
        if(!aborted || !aborted->isBoolean() || aborted->boolean() || text(score,"leaderboard")!="sys_standard") continue;
        auto player=text(score,"user_uuid");
        std::transform(player.begin(),player.end(),player.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
        uint64_t number=0;if((!community && !playerId(player)) || !unsignedScore(score.find("score"),&number)) continue;
        if(community) player="00000000-0000-4000-8000-000000000001";
        // Session identity survives retransmission at another timestamp. Older
        // logs without one use their exact event identity; equal scores alone
        // never identify a duplicate game.
        const auto id=digest(game+"|"+model+"|"+version+"|"+player+"|"+
            (session.empty()?line:session)+"|"+std::to_string(ordinal));
        HistoryEntry entry{id,game,model,version,player,"Local play",number,when};
        entry.eligible=true;
        if(!community && legacyValid) {
            const auto legacy=digest(legacyGame+"|"+legacyModel+"|"+legacyVersion+"|"+player+"|"+
                (session.empty()?line:session)+"|"+std::to_string(ordinal));
            if(legacy!=id)entry.legacyIds.push_back(legacy);
        }
        if(valid(entry)) result.push_back(std::move(entry));
    }
    if(community && !result.empty()) {
        auto winner=*std::max_element(result.begin(),result.end(),[](const auto &a,const auto &b){return a.score<b.score;});
        // One completed multiplayer game is one community result, independent of IC identities.
        winner.id=digest(game+"|"+model+"|"+version+"|"+(session.empty()?line:session));
        if(legacyValid) {
            const auto legacy=digest(legacyGame+"|"+legacyModel+"|"+legacyVersion+"|"+(session.empty()?line:session));
            if(legacy!=winner.id)winner.legacyIds.push_back(legacy);
        }
        if(!title.empty() && !session.empty()) {
            // Shared ROMs previously inherited the profile's edition. Include each
            // old edition identity so a rename cannot bypass a previous rescind.
            for(const auto &oldVersion:{version,legacyVersion})for(const auto *oldModel:{"PRO","PRE","LE"}) {
                const auto legacy=digest(game+"|"+oldModel+"|"+oldVersion+"|"+session);
                if(legacy!=winner.id && std::find(winner.legacyIds.begin(),winner.legacyIds.end(),legacy)==winner.legacyIds.end())
                    winner.legacyIds.push_back(legacy);
            }
        }
        winner.player.clear();
        return {winner};
    }
    return result;
}

std::vector<HistoryEntry> parseScoreEvent(const std::string &line,const std::string &profile) {
    return parseEvent(line,profile,false);
}
std::vector<HistoryEntry> parseCommunityScoreEvent(const std::string &line,const std::string &profile,bool *unresolved) {
    return parseEvent(line,profile,true,unresolved);
}

std::string encodeScoreEntry(const HistoryEntry &e) {
    Value::Array aliases;for(const auto &id:e.legacyIds)aliases.emplace_back(id);
    return json::encode(Value(Value::Object{{"schema",Value(json::Number{"1"})},
        {"id",Value(e.id)},{"game",Value(e.game)},{"model",Value(e.model)},{"version",Value(e.version)},
        {"player",Value(e.player)},{"location",Value(e.location)},
        {"legacy_ids",Value(aliases)},
        {"score_eligible",Value(e.eligible)},
        {"score",Value(json::Number{std::to_string(e.score)})},{"played_unix",Value(json::Number{std::to_string(e.playedUnix)})}}));
}

unsigned HistoryArchive::collect(const fs::path &root,const std::vector<HistorySource> &sources,const std::atomic<bool> &cancel) {
    unsigned failures=0;std::set<fs::path> seen;
    for(const auto &source:sources) {
        if(cancel.load()) break;
        const auto path=source.state/L"local_ic/events.jsonl";
        if(!seen.insert(path).second) continue;
        std::error_code ec;if(!fs::exists(path,ec)) {if(ec)++failures;continue;}
        const auto size=fs::file_size(path,ec);if(ec) {++failures;continue;}
        const auto stamp=fs::last_write_time(path,ec);if(ec) {++failures;continue;}
        const auto revision=std::make_pair(size,stamp);
        if(revisions_.count(path) && revisions_.at(path)==revision) continue;
        std::ifstream file(path,std::ios::binary);if(!file) {++failures;continue;}
        bool ok=true;std::string line;uintmax_t bytes=0;
        while(bytes<size && file) {
            line.clear();bool complete=false,oversized=false;char byte=0;
            // Bound a malformed line's memory use, not the lifetime of a log.
            while(bytes<size && file.get(byte)) {
                ++bytes;
                if(byte=='\n'){complete=true;break;}
                if(line.size()<128*1024)line.push_back(byte);else oversized=true;
                if((bytes%65536)==0 && cancel.load())break;
            }
            if(cancel.load()) {ok=false;break;}
            // Never checkpoint an incomplete line while the runtime is writing.
            if(!complete) {ok=false;break;}
            if(oversized) {ok=false;++failures;continue;}
            Value event, payload;
            if(!json::parse(line,&event) || (text(event,"kind")=="session_end" &&
               !json::parse(text(event,"payload"),&payload))) {
                ok=false;++failures;continue;
            }
            bool unresolved=false;
            for(const auto &entry:parseEvent(line,source.profile,false,&unresolved))
                if(!save(root,entry)) {ok=false;++failures;}
            if(unresolved){ok=false;++failures;}
        }
        if(file.bad()) {ok=false;++failures;}
        if(ok) revisions_[path]=revision;
    }
    return failures;
}

unsigned loadScoreHistory(const fs::path &root,const std::string &player,std::vector<HistoryEntry> *entries) {
    if(!entries) return 0;
    entries->clear();
    if(player.empty()) return 0;
    if(!playerId(player)) return 1;
    std::error_code ec;const auto directory=root/player;
    if(!fs::exists(directory,ec)) return ec?1:0;
    unsigned failures=0;
    fs::recursive_directory_iterator it(directory,fs::directory_options::none,ec),end;
    if(ec) return 1;
    for(;it!=end;it.increment(ec)) {
        if(ec) {++failures;break;}
        if(it->is_symlink(ec)) {it.disable_recursion_pending();continue;}
        if(!it->is_regular_file(ec) || it->path().extension()!=L".json") continue;
        if(it->file_size(ec)>8192 || ec) {++failures;continue;}
        std::ifstream file(it->path(),std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(file)),{});
        HistoryEntry entry;
        if(!decode(bytes,&entry) || entry.player!=player || it->path().stem().string()!=entry.id ||
           it->path().parent_path().filename().string()!=entry.game) {++failures;continue;}
        entries->push_back(std::move(entry));
    }
    std::set<std::string> superseded;
    for(const auto &entry:*entries)for(const auto &id:entry.legacyIds)superseded.insert(id);
    entries->erase(std::remove_if(entries->begin(),entries->end(),[&](const auto &entry){return superseded.count(entry.id);}),entries->end());
    std::sort(entries->begin(),entries->end(),[](const auto &a,const auto &b){return a.playedUnix!=b.playedUnix?a.playedUnix>b.playedUnix:a.id<b.id;});
    return failures;
}

std::wstring scoreHistoryTranscript(const std::string &game,const std::vector<HistoryEntry> &entries) {
    std::wstring output,day;
    for(const auto &entry:entries) {
        if(entry.game!=game) continue;
        const auto date=recordedTimeText(entry.playedUnix);
        if(date!=day) {day=date;if(!output.empty())output+=L"\r\n";output+=day+L"\r\n";}
        ULARGE_INTEGER ticks{};ticks.QuadPart=(entry.playedUnix+11644473600ULL)*10000000ULL;
        FILETIME file{ticks.LowPart,ticks.HighPart};SYSTEMTIME utc{},local{};wchar_t time[64]{};
        if(FileTimeToSystemTime(&file,&utc) && SystemTimeToTzSpecificLocalTime(nullptr,&utc,&local))
            GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,TIME_NOSECONDS,&local,nullptr,time,64);
        output+=std::wstring(time)+L"   "+scoreText(entry.score)+L"   "+modelClassLabel(modelClassIndex(entry.model))+
            L"   "+(entry.version.empty()?L"Version unknown":L"v"+wide(entry.version))+
            (entry.eligible?L"   Play mode\r\n":L"   Launch mode unknown (not shareable)\r\n");
    }
    return output.empty()?L"No completed games recorded for this player yet.\r\n\r\nPlay while signed into a local player, then refresh. All models and versions appear here. Older personal-best records do not contain a complete game history.":output;
}

bool resetPersonalBest(const fs::path &root,const std::string &player,const std::string &game,
                       size_t modelClass,uint64_t now) {
    if(!playerId(player) || !identifier(game) || modelClass>=kModelClassCount || !now) return false;
    const auto model=modelsInClass(modelClass).front();
    const auto directory=root/L"resets"/player;
    std::error_code error;fs::create_directories(directory,error);if(error)return false;
    const auto path=directory/(game+"_"+model+".json"),temporary=directory/(game+"_"+model+".tmp");
    std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
    file<<json::encode(Value(Value::Object{{"reset_unix",Value(json::Number{std::to_string(now)})}}));file.close();
    return file.good() && MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

unsigned personalBests(const fs::path &root,const std::string &player,const std::vector<HistoryEntry> &entries,
                       std::vector<Game> *games) {
    if(!games)return 0;
    for(auto &game:*games){game.scores={};game.achievedUnix={};}
    if(player.empty())return 0;
    if(!playerId(player))return 1;
    unsigned failures=0;
    for(auto &game:*games)for(size_t index=0;index<kModelClassCount;++index) {
        if(!identifier(game.id)){++failures;continue;}
        // Every model token in the class has its own reset record, so a
        // Premium reset saved before the editions merged still bounds the class.
        uint64_t cutoff=0;bool unreadable=false;
        for(const auto &model:modelsInClass(index)) {
            const auto path=root/L"resets"/player/(game.id+"_"+model+".json");
            std::error_code error;
            if(fs::exists(path,error)) {
                std::ifstream file(path,std::ios::binary);std::string bytes(1025,'\0');file.read(bytes.data(),bytes.size());bytes.resize(file.gcount());
                Value value;uint64_t reset=0;
                if(!json::parse(bytes,&value,nullptr,1024) || !unsignedScore(value.find("reset_unix"),&reset)) {unreadable=true;break;}
                cutoff=std::max(cutoff,reset);
            }else if(error){unreadable=true;break;}
        }
        if(unreadable){++failures;continue;}
        for(const auto &entry:entries)if(entry.player==player && entry.game==game.id && modelClassIndex(entry.model)==index &&
            entry.eligible && entry.playedUnix>cutoff && (!game.scores[index] || entry.score>*game.scores[index])) {
            game.scores[index]=entry.score;game.achievedUnix[index]=entry.playedUnix;
        }
    }
    return failures;
}
} // namespace kiki::native::scores

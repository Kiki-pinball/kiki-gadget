#include "LedFadeTrace.h"
#include "LedReplay.h"
#include "../../../core/Json.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kiki::native::led_replay {
namespace {
const json::Value &field(const json::Value &v, const char *key) {
    const auto *p = v.find(key);
    if (!p) throw std::runtime_error(std::string("Missing field: ") + key);
    return *p;
}
std::uint64_t number(const json::Value &v, std::uint64_t max) {
    std::uint64_t n;
    if (!v.unsignedInteger(&n) || n > max) throw std::runtime_error("Number outside supported range");
    return n;
}
std::uint64_t number(const json::Value &v, const char *key, std::uint64_t max) {
    return number(field(v,key),max);
}
std::string text(const json::Value &v, const char *key) {
    const auto &x = field(v,key);
    if (!x.isString() || x.string().size() > 4096) throw std::runtime_error("Invalid text field");
    return x.string();
}
const json::Value::Array &array(const json::Value &v, std::size_t max) {
    if (!v.isArray() || v.array().size() > max) throw std::runtime_error("Invalid or oversized list");
    return v.array();
}
}
bool parseFadeTrace(std::string_view bytes, FadeTraceReport *report, std::string *error) {
    if (!report) return false;
    *report = {};
    try {
        json::Value root;
        std::string why;
        if (!json::parse(bytes,&root,&why,4*1024*1024)) throw std::runtime_error(why);
        if (text(root,"format") != "kiki-fade-trace" || number(root,"version",1) != 1 ||
            number(root,"tick_ns",781250) != 781250)
            throw std::runtime_error("Unsupported fade trace format");
        FadeTraceReport result;
        result.profile = text(root,"profile");
        result.firmwareHash = text(root,"firmware_sha256");
        if (result.profile != "DEADPOOL_LE/1.16.0" || result.firmwareHash !=
            "f1e8c0933a5dc6619c2555250bb7c0c7d14faaf49968472fea7f16da1029b233")
            throw std::runtime_error("This view requires the verified Deadpool LPC1313 trace");
        std::size_t totalPoints = 0, totalCommands = 0;
        for (const auto &v : array(field(root,"traces"),32)) {
            FadeTrace t;
            t.name=text(v,"name"); t.description=text(v,"description"); t.source=text(v,"source");
            t.slot=static_cast<int>(number(v,"slot",31)); t.index=static_cast<int>(number(v,"index",95));
            for (const auto &c : array(field(v,"commands"),20000)) {
                FadeCommand command;
                command.ns=number(c,"time_ns",610000000000ULL);
                command.line=number(c,"line",1000000000);
                command.opcode=static_cast<int>(number(c,"command",255));
                command.target=static_cast<int>(number(c,"target",255));
                command.count=static_cast<int>(number(c,"count",255));
                if (!field(c,"invalidates").isBoolean()) throw std::runtime_error("Missing state confidence");
                command.invalidates=field(c,"invalidates").boolean();
                for (const auto &b : array(field(c,"payload"),253)) command.payload.push_back(static_cast<unsigned>(number(b,255)));
                if (!t.commands.empty() && command.ns<t.commands.back().ns) throw std::runtime_error("Commands run backwards");
                t.commands.push_back(std::move(command));
            }
            FadeModel model;
            std::size_t cursor=0;
            for (const auto &row : array(field(v,"samples"),20000)) {
                const auto &a=array(row,3);
                if (a.size()!=3) throw std::runtime_error("Sample must contain time, raw level and confidence");
                FadePoint p;
                p.ns=number(a[0],610000000000ULL); p.raw=static_cast<unsigned>(number(a[1],65535));
                p.known=number(a[2],1)!=0;
                if (!t.points.empty() && p.ns<=t.points.back().ns) throw std::runtime_error("Sample times are not increasing");
                while (cursor<t.commands.size() && t.commands[cursor].ns<=p.ns) {
                    const auto &c=t.commands[cursor++];
                    if (c.invalidates) model.invalidate();
                    else {
                        Event e; e.slot=t.slot; e.index=t.index; e.level=c.target;
                        e.fade=c.count!=0; e.fadeTime=c.count; e.fadeKnown=true;
                        model.apply({e},c.ns/1000000,true);
                    }
                }
                const auto *transition=model.find(t.slot,t.index);
                p.known=p.known && transition && transition->known(p.ns/1000000);
                p.modeled=transition ? transition->level(p.ns/1000000) : 0;
                if (p.known) t.maximumDifference=std::max(t.maximumDifference,std::abs(p.firmwarePercent()-p.modelPercent()));
                t.outsideRange=t.outsideRange || (p.known && p.raw>32768);
                t.points.push_back(p);
            }
            if (t.points.size()<2 || t.commands.empty()) throw std::runtime_error("Trace has no usable timeline");
            totalPoints+=t.points.size(); totalCommands+=t.commands.size();
            if (totalPoints>100000 || totalCommands>40000) throw std::runtime_error("Report is too large");
            result.traces.push_back(std::move(t));
        }
        if (result.traces.empty()) throw std::runtime_error("Report contains no lamps");
        *report=std::move(result);
        return true;
    } catch (const std::exception &e) {
        if (error) *error=e.what();
        return false;
    }
}
}

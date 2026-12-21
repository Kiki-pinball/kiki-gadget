#include "RomTools.h"
#include "Widgets.h"
#include "ToolMenus.h"
#include "ToolView.h"
#include "core/Json.h"
#include "modules/runtime/sessions/SwitchHistory.h"
#include "platform/ImportFile.h"
#include "modules/workspace/tooling/PlayfieldBundleStore.h"
#include "modules/workspace/tooling/ManualDrawing.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#include <array>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <openssl/evp.h>
#include <cstdlib>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

namespace kiki::lite::ui {
using namespace native;
namespace {
using json::Value;
using Object = Value::Object;
using Clock = std::chrono::steady_clock;
constexpr const char *names[] = {strings::switches,strings::playfield,strings::performance,strings::devices};
constexpr const char *views[] = {"matrix","lights","performance","devices"};
constexpr unsigned matrix = 0, playfield = 1, metrics = 2, devices = 3;
const std::map<std::string_view,std::string_view> assets = {
#include "DesktopAssets.inc"
};
std::string asset(std::string_view key) { return std::string(assets.at(key)); }

struct Catalog final : playfield_bundles::Provider {
    std::string model;
    std::vector<std::string> models() const override { return {model}; }
    bool read(const std::string &id,const std::string &path,std::string *bytes) const override {
        auto found = assets.find(id+"/"+path);
        if (found == assets.end()) return playfield_bundles::readManualDrawing(*this,id,path,bytes);
        *bytes = found->second;
        return true;
    }
};

Value text(const char *s) { return Value(std::string(s ? s : "")); }
template<class T> Value number(T n) { return Value(json::Number{std::to_string(n)}); }
void replace(std::string &s,const std::string &before,const std::string &after) {
    for (size_t i=0;(i=s.find(before,i)) != std::string::npos;i+=after.size())
        s.replace(i,before.size(),after);
}

// Keep all content in memory and use the same page, client-side controls,
// layout data and live diagnostics protocol as the Windows tool windows.
} // namespace
std::string desktopToolDocument(unsigned index,const std::string &profile,bool fps) {
    Catalog catalog;
    catalog.model = profile.substr(0,profile.find('/'));
    Object labels{{"liveTestRom",text(strings::liveTestRom)},{"testRom",text(strings::testRom)},
                  {"pin",text(strings::pin)},{"unpin",text(strings::unpin)},{"title",text(names[index])},
                  {"capture",text(strings::pressKey)},{"on",text(strings::fpsOn)},{"off",text(strings::fpsOff)},{"unavailable",text(strings::noLayout)}};
    Object initial{{"profile",Value(profile)},{"view",text(views[index])},{"overlay",Value(fps)},
                   {"labels",Value(std::move(labels))}};
    if (index == playfield) {
        playfield_bundles::Store store(&catalog,L"");
        auto bundle = store.bundleJson(catalog.model);
        if (bundle && json::parse(*bundle,&initial["bundle"],nullptr,8*1024*1024)) {
            // WebKit has no loopback server. Supply only this model's PNGs
            // through the document's existing data-only image policy.
            Value::Array images;
            const auto *overlays = initial["bundle"].find("overlays");
            const auto count = overlays && overlays->isArray() ? overlays->array().size() : 0;
            for (size_t i=0;i<count;++i) {
                std::string url;
                if (auto png = store.artworkBytes(catalog.model,static_cast<int>(i))) {
                    url = "data:image/png;base64,";
                    const auto prefix = url.size();
                    url.resize(prefix + 4*((png->size()+2)/3)+1);
                    const int length = EVP_EncodeBlock(reinterpret_cast<unsigned char *>(url.data()+prefix),
                        reinterpret_cast<const unsigned char *>(png->data()),static_cast<int>(png->size()));
                    url.resize(length > 0 ? prefix + length : 0);
                }
                images.emplace_back(std::move(url));
            }
            initial["images"] = Value(std::move(images));
        }
        json::parse(store.sessionJson(),&initial["session"]);
    } else initial["session"] = Value(Object{{"bundles",Value(Value::Array{})},{"read_only",Value(true)}});
    auto args = json::encode(Value(std::move(initial)),0);
    replace(args,"<","\\u003c");
    const auto bridge = "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
        "style-src 'unsafe-inline'; script-src 'unsafe-inline'; img-src data:\"><script>window.lite="+
        args+";\n"+asset("DesktopBridge.js")+"</script>";
    auto html = asset(index == metrics ? "index.html" : "editor.html");
    replace(html,"<head>","<head>"+bridge);
    if (index == metrics) {
        replace(html,"<link rel=\"stylesheet\" href=\"performance.css\">","<style>"+asset("performance.css")+"</style>");
        replace(html,"<script src=\"performance.js\" defer></script>","");
        auto script = asset("performance.js");
        replace(script,"'Live \xc2\xb7 separate metrics worker'","window.lite.labels.liveTestRom");
        replace(script,"'This Gadget instance and its WebView2 descendants. A locally hosted Kiki runtime is included. Metrics worker is separate.'","window.lite.labels.testRom");
        replace(html,"</body>","<script>"+script+"</script></body>");
    } else {
        liteMenus(&html);
        replace(html,"<link rel=\"stylesheet\" href=\"/static/editor.css\">","<style>"+asset("editor.css")+"</style>");
        for (auto name : {"canvas","editor","panels","controls","diagnostics","views","workspace-panels"}) {
            auto file = std::string(name)+".js";
            auto script = asset(file);
            replace(script,"window.location.search","window.liteSearch");
            replace(script,"window.history.replaceState","void ");
            replace(script,"history.replaceState","void ");
            replace(html,"<script src=\"/static/"+file+"\"></script>","<script>"+script+"</script>");
        }
    }
    return html;
}

namespace {
struct Device {
    std::string id,name,address,table,type;
    int slot = -1,index = -1;
    uint32_t kind = 0, value = 0, count = 0;
    bool known = false, requested = false;
    uint64_t last = 0;
    void update(uint32_t current,uint64_t now) {
        if (current && !value) { ++count; last = now; }
        value = current;
        known = true;
    }
};

uint64_t milliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}
uint64_t residentBytes() {
#ifdef __APPLE__
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(),MACH_TASK_BASIC_INFO,reinterpret_cast<task_info_t>(&info),&count)==KERN_SUCCESS)
        return info.resident_size;
#else
    uint64_t size, resident;
    if (std::ifstream("/proc/self/statm") >> size >> resident)
        return resident*sysconf(_SC_PAGESIZE);
#endif
    return 0;
}
}

struct RomTools::Impl {
    DesktopSession &runtime;
    bool &fps;
    std::string profile,model;
    std::array<std::unique_ptr<ToolView>,4> panes;
    std::array<bool,4> pinned{};
    std::vector<Device> rows;
    std::vector<quick_switch::Candidate> switches;
    std::map<std::pair<uint32_t,std::string>,size_t> signals;
    std::vector<std::pair<size_t,size_t>> lights;
    std::map<std::string,uint64_t> held;
    switch_history::Buffer history;
    bool historyVisible = false;
    uint64_t revision = 1, lastUpdate = 0, lastPerf = milliseconds();
    std::clock_t lastCpu = std::clock();

    Impl(DesktopSession &session,bool &overlay) : runtime(session),fps(overlay),
        profile(runtime.profile().profile_id_utf8),model(profile.substr(0,profile.find('/'))) {
        const auto &api = runtime.api();
        const auto &p = runtime.profile();
        auto add = [&](const auto &item,const char *table,const char *type,uint32_t kind,int slot,int index) {
            if (!item.manual_id_utf8) return;
            Device row{item.manual_id_utf8,item.name_utf8 ? item.name_utf8 : "",
                       item.address_utf8 ? item.address_utf8 : "",table,type,slot,index,kind};
            if (!kind) switches.push_back({wide(row.id),wide(row.name)});
            if (row.table=="light") {
                char *end;
                auto id = std::strtoul(row.id.c_str(),&end,10);
                if (end != row.id.c_str() && !*end && id<1024) lights.emplace_back(id,rows.size());
            } else signals[{kind,row.id}] = rows.size();
            rows.push_back(std::move(row));
        };
        for (unsigned i=0;i<p.switch_count;++i) {
            kiki_machine_switch_info_t s{};
            s.struct_size = sizeof(s);
            if (!api.machineProfileGetSwitch(profile.c_str(),i,&s)) add(s,"switch","SWITCH",0,-1,-1);
        }
        for (unsigned i=0;api.machineProfileGetLamp && i<p.lamp_count;++i) {
            kiki_machine_lamp_info_t l{};
            l.struct_size = sizeof(l);
            if (!api.machineProfileGetLamp(profile.c_str(),i,&l)) {
                bool gi = l.kind == KIKI_MACHINE_LAMP_GI;
                add(l,"light",gi ? "GI" : "LAMP",gi ? KIKI_OUTPUT_GI : KIKI_OUTPUT_LAMP,l.slot,l.index);
            }
        }
        for (unsigned i=0;api.machineProfileGetDriver && i<p.driver_count;++i) {
            kiki_machine_driver_info_t d{};
            d.struct_size = sizeof(d);
            if (!api.machineProfileGetDriver(profile.c_str(),i,&d)) {
                bool motor = d.kind == KIKI_MACHINE_DRIVER_MOTOR || d.kind == KIKI_MACHINE_DRIVER_SERVO;
                add(d,motor ? "motor" : "driver",motor ? "MOTOR" : "DRIVER",
                    motor ? KIKI_OUTPUT_MOTOR : KIKI_OUTPUT_COIL,d.slot,d.index);
            }
        }
        runtime.onOutput = [this](const kiki_devbus_event_t &event) {
            const auto id = std::string(event.manual_id,strnlen(event.manual_id,sizeof(event.manual_id)));
            const bool sw = event.kind==KIKI_DEVBUS_SWITCH;
            if (sw) history.append({0,event.sequence,event.timestamp_ns,wide(id),
                wide(std::string(event.name,strnlen(event.name,sizeof(event.name)))),event.logical!=0,true});
            const bool servo = event.kind==KIKI_DEVBUS_SERVO;
            if (!sw && !servo && event.kind!=KIKI_DEVBUS_DRIVER) return;
            if (!std::strncmp(event.operation,"config",sizeof(event.operation))) return;
            auto found = signals.find({sw ? 0u : unsigned(KIKI_OUTPUT_COIL),id});
            if (!sw && found==signals.end()) found = signals.find({KIKI_OUTPUT_MOTOR,id});
            if (found==signals.end()) return;
            auto &row = rows[found->second];
            const auto value = sw ? event.logical : servo ? event.position : event.level;
            row.update(value,milliseconds());
        };
        runtime.onLights = [this](const LightingSample &sample) {
            const auto now = milliseconds();
            for (const auto &[id,i] : lights)
                rows[i].update(rows[i].kind==KIKI_OUTPUT_GI ? sample.gi[id] : sample.lamps[id],now);
        };
    }
    ~Impl() { runtime.onOutput = {}; runtime.onLights = {}; release(); }
    void release() {
        for (auto &[id,until] : held) runtime.setSwitch(id,false);
        held.clear();
        ++revision;
    }
    void action(unsigned index,const std::string &command) {
        if (!panes[index]) return;
        if (command=="pin") { panes[index]->pin(pinned[index]=!pinned[index]); return; }
        if (index==metrics && command=="fps") { fps=!fps; return; }
        const auto token = std::to_string(revision);
        if (index==devices && command=="inventory:"+token+":reset") {
            for (auto &row : rows) row.count = 0;
            return;
        }
        const auto prefix = "switch:"+token+":";
        if (index!=matrix || !command.starts_with(prefix)) return;
        auto op = command.substr(prefix.size());
        if (op=="release-all") { release(); return; }
        if (op=="history") { historyVisible = !historyVisible; return; }
        const auto sep = op.find(':');
        if (sep==std::string::npos) return;
        auto id = op.substr(sep+1);
        op.resize(sep);
        if (op=="bind") { ++revision; return; }
        if (op=="quick") {
            using enum quick_switch::Action;
            static const std::map<std::string,quick_switch::Action> keys{
                {"start",Start},{"coin",Coin},{"select",ServiceSelect},{"minus",ServiceMinus},
                {"plus",ServicePlus},{"back",ServiceBack},{"left",LeftFlipper},
                {"right",RightFlipper},{"action",ActionButton}};
            auto key = keys.find(id);
            if (key == keys.end()) return;
            auto match = quick_switch::resolve(key->second,switches);
            if (!match) return;
            id = utf8(match->manualId);
            op = "tap";
        }
        if (op=="release") { runtime.setSwitch(id,false); held.erase(id); }
        else if ((op=="tap" || op=="hold") && runtime.setSwitch(id,true))
            held[id] = op=="tap" ? milliseconds()+100 : UINT64_MAX;
    }

    Value snapshot(unsigned index,uint64_t now) {
        Value::Array list,lights,inputs,drivers;
        for (auto &r : rows) {
            if (index==matrix && r.kind) continue;
            if (index==playfield) {
                if (!r.known) continue;
                auto &group = !r.kind ? inputs : r.table=="light" ? lights : drivers;
                group.emplace_back(Object{{"id",Value(r.id)},{"value",number(r.value)}});
                continue;
            }
            // Device keys are protocol identifiers, independent of the displayed names.
            const auto *label = r.table=="switch" ? strings::deviceSwitch :
                r.table=="light" ? (r.kind==KIKI_OUTPUT_GI ? strings::deviceGi : strings::deviceLamp) :
                r.table=="motor" ? strings::deviceMotor : strings::deviceDriver;
            list.emplace_back(Object{{"id",Value(r.id)},{"name",Value(r.name)},{"address",Value(r.address)},
                {"key",Value(r.type+":"+r.id)},{"table",Value(r.table)},{"type",text(label)},
                {"slot",number(r.slot)},{"index",number(r.index)},{"value",number(r.value)},
                {"stateKnown",Value(r.known)},{"active",Value(bool(r.value))},{"visible",Value(bool(r.value))},
                {"requested",Value(r.requested)},{"binding",text("")},{"activitySupported",Value(true)},
                {"count",number(r.count)},{"lastFiredMs",number(r.last)},{"recent",Value(now-r.last<300)}});
        }
        Object state{{"profile",Value(profile)},{"connected",Value(true)},{"status",text("")}};
        if (index==playfield) state["devices"] = Value(Object{{"lamps",Value(std::move(lights))},
            {"switches",Value(std::move(inputs))},{"drivers",Value(std::move(drivers))}});
        else {
            Value::Array entries;
            if (index==matrix && historyVisible) {
                const auto batch = history.read(0);
                for (auto i=batch.edges.rbegin();i!=batch.edges.rend() && entries.size()<100;++i)
                    entries.emplace_back(std::to_string(i->sequence)+"   "+utf8(i->manualId)+"   "+
                        utf8(i->name)+"   "+(i->closed ? strings::switchClosed : strings::switchOpen));
            }
            state[index==matrix ? "switchControl" : "inventory"] = Value(Object{
            {"history",Value(std::move(entries))},{"historyVisible",Value(historyVisible)},
            {"view",text(views[index])},{"connected",Value(true)},{"controllable",Value(true)},
            {"gameId",Value(model)},{"token",Value(std::to_string(revision))},
            {"nowMs",number(now)},{"rows",Value(std::move(list))}});
        }
        return Value(std::move(state));
    }
    Value performance(uint64_t now) {
        const auto cpu = std::clock();
        const double usage = 100000.0*(cpu-lastCpu)/CLOCKS_PER_SEC/(now-lastPerf);
        lastCpu = cpu;
        lastPerf = now;
        const auto stats = runtime.videoStats();
        Object process{{"group",text("gadget")},{"name",text(strings::testRom)},{"pid",number(getpid())},
            {"kiki",Value(true)},{"ram",number(residentBytes())},{"cpu",number(usage)}};
        Value current(Object{{"tick",number(now)},{"timestamp",number(std::time(nullptr)*1000LL)},
            {"collectionMs",number(0)},{"cores",Value(Value::Array{})},{"gpus",Value(Value::Array{})},
            {"processes",Value(Value::Array{Value(std::move(process))})}});
        char video[192];
        std::snprintf(video,sizeof video,strings::videoCounters,
            static_cast<unsigned long long>(stats.hardware_decoded_frames),
            static_cast<unsigned long long>(stats.software_decoded_frames),
            static_cast<unsigned long long>(stats.hardware_fallbacks));
        return Value(Object{{"history",Value(Value::Array{current})},{"current",current},{"error",text(video)}});
    }
    void refresh() {
        ToolView::pump();
        const auto now = milliseconds();
        for (auto it=held.begin();it!=held.end();) {
            if (now<it->second) { ++it; continue; }
            runtime.setSwitch(it->first,false);
            it=held.erase(it);
        }
        if (now-lastUpdate<100) return;
        lastUpdate = now;
        if (panes[matrix] || panes[playfield] || panes[devices]) for (auto &r : rows) {
            if (r.kind) continue;
            kiki_switch_diagnostics_t state{};
            if (runtime.switchState(r.id,state)) {
                r.update(state.visible_closed,now);
                r.requested = state.desired_closed;
            }
        }
        for (unsigned i=0;i<panes.size();++i) {
            auto &pane = panes[i];
            if (!pane) continue;
            if (!pane->visible()) {
                if (i==matrix) release();
                pane.reset();
                continue;
            }
            if (i==metrics && now-lastPerf<1000) continue;
            pane->evaluate("window.acceptFrame && window.acceptFrame("+
                json::encode(i==metrics ? performance(now) : snapshot(i,now),0)+")");
        }
    }
};

RomTools::RomTools(DesktopSession &session)
    : impl_(std::make_unique<Impl>(session,fps)) {}
RomTools::~RomTools() = default;
void RomTools::show(unsigned index) {
    auto &pane = impl_->panes.at(index);
    if (pane && pane->visible()) { pane->present(); return; }
    impl_->pinned[index] = false;
    pane = ToolView::open(names[index],desktopToolDocument(index,impl_->profile,fps),
        [this,index](const auto &message){impl_->action(index,message);});
    if (!pane) showAlert(strings::noWebKit);
}
void RomTools::refresh() { impl_->refresh(); }
const std::vector<quick_switch::Candidate> &RomTools::switches() const { return impl_->switches; }
} // namespace kiki::lite::ui

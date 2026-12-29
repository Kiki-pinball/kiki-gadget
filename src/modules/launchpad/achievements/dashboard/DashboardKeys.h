#pragma once
#include "DashboardData.h"
#include "platform/windows/InputMonitor.h"

namespace kiki::native::achievements::dashboard {
inline constexpr UINT_PTR captureTimer=8;
inline constexpr size_t keyCount=4;

inline std::string assignedPlayer(const ViewerContext &context, const std::string &owner,
                                  const bindings::Assignment &key, size_t slot) {
    if (key.playerId.empty()) {
        if (slot!=0 || (key.keyboard.empty() && key.gamepad.empty())) return {};
        return owner.empty() ? localToken(context,context.activePlayer) : "online";
    }
    if (bindings::isWebsitePlayer(key.playerId))
        return key.playerId==bindings::websitePlayer(wide(owner)) ? "online" : "";
    for (size_t i=0;i<context.players.size();++i)
        if (key.playerId==wide(context.players[i].id)) return localId(i);
    return {};
}

inline std::wstring playerId(const ViewerContext &context, const std::string &owner, const std::string &id) {
    if (id=="online") return bindings::websitePlayer(wide(owner));
    const auto *player=local(context,id);
    return player ? wide(player->id) : std::wstring();
}

inline Value keyMessage(const PlayerKeys &keys, const ViewerContext &context, const std::string &owner) {
    Array result;
    for (size_t i=0;i<keyCount;++i) {
        const auto &key=keys[i];
        const auto id=assignedPlayer(context,owner,key,i);
        const auto label=[](const auto &value) {
            return str(value.empty() ? std::wstring() : bindings::label(value));
        };
        result.emplace_back(Object{{"id",str(id)},{"keyboard",label(key.keyboard)},
            {"controller",label(key.gamepad)},{"missing",Value(!key.playerId.empty() && id.empty())}});
    }
    return Value(std::move(result));
}

inline std::wstring conflicts(const PlayerKeys &keys, const std::wstring &encoded, size_t slot) {
    std::wstring names;
    for (size_t i=0;i<keys.size();++i) {
        if (i==slot || (!bindings::conflicts(encoded,keys[i].keyboard) &&
                       !bindings::conflicts(encoded,keys[i].gamepad))) continue;
        if (!names.empty()) names+=L", ";
        names+=bindings::kActionNames[i];
    }
    return names;
}

// Only the native keyboard/controller monitor supplies a binding. The page
// asks to listen, then explicitly confirms the captured input and player.
struct Shortcuts {
    View::ReadKeys read;
    View::SaveKey save;
    std::function<void(Object)> emit;
    HWND window=nullptr;
    size_t position=keyCount;
    bindings::Input input{};
    struct Capture {
        Shortcuts *keys;
        void operator()(bindings::Input value) const { keys->receive(value); }
    };

    bool listening() const {
        const auto *target=bindings::captureConsumer.target<Capture>();
        return target && target->keys==this;
    }
    void stop() {
        if (listening()) bindings::captureConsumer={};
        if (window) KillTimer(window,captureTimer);
        position=keyCount;
        input={};
    }
    void start(HWND parent,size_t slot) {
        stop();
        if (!read || !save || slot>=keyCount || bindings::capturing() ||
            GetForegroundWindow()!=GetAncestor(parent,GA_ROOT)) {
            emit({{"type",str("error")},{"text",str("Return to Gadget and select the key box to try again.")}});
            return;
        }
        window=parent;
        position=slot;
        bindings::captureConsumer=Capture{this};
        SetTimer(parent,captureTimer,30000,nullptr);
    }
    void receive(bindings::Input value) {
        if (!listening()) return;
        if (!IsWindowVisible(window) || GetForegroundWindow()!=GetAncestor(window,GA_ROOT)) {
            stop();
            emit({{"type",str("error")},{"text",str("Select the key box to resume capture in Gadget.")}});
            return;
        }
        const auto encoded=bindings::encode(value);
        if (!bindings::decode(encoded).code) return;
        bindings::captureConsumer={};
        KillTimer(window,captureTimer);
        input=value;
        emit({{"type",str("captured")},{"slot",number(position)},{"label",str(bindings::label(encoded))},
              {"conflict",str(conflicts(read(),encoded,position))}});
    }
    std::wstring assign(size_t slot, const std::wstring &id, bool clear, bool isDefault=false) {
        if (!read || !save || slot>=keyCount) return L"Player keys are unavailable.";
        bindings::Assignment next;
        if (!clear) {
            if (id.empty()) return L"Select a player from this PC.";
            if (slot!=position || !input.code) return L"Record a key before saving.";
            const auto existing=read();
            // Never reassign another person's other device behind their back.
            if (existing[slot].playerId==id || (slot==0 && isDefault && existing[slot].playerId.empty()))
                next=existing[slot];
            next.playerId=id;
            (input.kind==L'J' ? next.gamepad : next.keyboard)=bindings::encode(input);
        }
        auto error=save(slot,next);
        if (error.empty()) stop();
        return error;
    }
};
} // namespace kiki::native::achievements::dashboard

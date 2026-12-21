#pragma once

#include <string>
#include <windows.h>

#include "modules/updates/availability/UpdatePreview.h"
#include <atomic>
#include <functional>

namespace kiki::gadget_app {
struct AppState;
void showUpdateTools(AppState *state);
void showUpdateChecklist(AppState *state);
namespace update_preview {
inline constexpr UINT_PTR PulseTimer=0x4b55;
using Model=native::update_preview::Model;
using Progress=native::update_progress::Notify;
enum class Result { Close, Options, Applied, Failed, PreviewDownload };
struct Actions {
    std::function<void(const std::atomic<bool>&,const Progress&)> preview;
    std::function<Model(const std::atomic<bool>&,const Progress&)> check;
    std::function<bool(HWND,const Model&)> confirm;
    std::function<bool(const Model&,const std::atomic<bool>&,const Progress&)> apply;
};
Result show(HWND owner,const std::wstring &palette,const std::wstring &configDirectory,
            const Actions &actions,Model &selection);
void forgetSharedChoices(const std::wstring &configDirectory);
void advanceReminders(const std::wstring &configDirectory);
void loadChoices(const std::wstring &configDirectory,Model &model);
}
}

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace kiki::native::vps_feedback { struct Release; }

namespace kiki::gadget_app::vps_ui {

struct Panel;
// Keep unfinished requests available while this checklist is open. Unlike
// the plan and checks, personal messages never go to the settings folder.
struct RequestDraft {
    std::optional<std::wstring> message;
    std::wstring profile;
};
std::unique_ptr<Panel> makeTablePermissions(const std::filesystem::path &config,
                                            const std::wstring &palette,
                                            const native::vps_feedback::Release &release);
std::unique_ptr<Panel> makePermissionRequest(const std::wstring &palette,
                                             const native::vps_feedback::Release &release,
                                             const std::wstring &author, const std::wstring &plan,
                                             RequestDraft *working = nullptr);

void showTablePermissions(HWND owner, const std::filesystem::path &config,
                          const std::wstring &palette, const native::vps_feedback::Release &release);

} // namespace kiki::gadget_app::vps_ui

#pragma once

#include "modules/runtime/sessions/advanced/AdvancedSession.h"
#include "modules/game_library/workbench/Workbench.h"
#include <functional>
#include <memory>

namespace kiki::native::switch_history {

class Window {
public:
    struct Impl;
    Window();
    ~Window();
    void initialize(HINSTANCE instance, const PortablePaths *paths,
                    workbench::Settings *settings, advanced_session::Session *session,
                    std::function<void(const std::wstring &)> saved);
    void setGame(const std::wstring &tableDirectory, const std::wstring &profile);
    void toggle(const std::wstring &tableDirectory, const std::wstring &profile);
    bool visible() const;
    void refresh();
    void close();
private:
    std::unique_ptr<Impl> impl_;
};

} // namespace kiki::native::switch_history

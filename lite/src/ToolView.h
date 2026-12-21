#pragma once
#include <functional>
#include <memory>
#include <string>

namespace kiki::lite::ui {
// Only receives commands from an embedded document. No server or user URLs.
class ToolView {
public:
    using Message = std::function<void(const std::string &)>;
    virtual ~ToolView() = default;
    virtual void present() = 0;
    virtual bool visible() const = 0;
    virtual void pin(bool pinned) = 0;
    virtual void evaluate(const std::string &script) = 0;
    static std::unique_ptr<ToolView> open(const char *title, const std::string &html, Message message);
    static void pump();
};
}

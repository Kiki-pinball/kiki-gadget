#include "ToolView.h"
#include <dlfcn.h>

namespace kiki::lite::ui {
namespace {
// GTK and WebKit are optional: setup, ROM playback and audio must launch
// on a system with no browser engine. Resolve the 4.1 C API only on use.
struct WebKit {
    void *lib = nullptr;
    using Pointer = void *;
    using Handler = void (*)();
    int (*init)(int *,char ***) = nullptr;
    Pointer (*window)(int) = nullptr;
    void (*title)(Pointer,const char *) = nullptr;
    void (*size)(Pointer,int,int) = nullptr;
    void (*above)(Pointer,int) = nullptr;
    void (*present)(Pointer) = nullptr;
    void (*add)(Pointer,Pointer) = nullptr;
    void (*show)(Pointer) = nullptr;
    void (*destroy)(Pointer) = nullptr;
    int (*iteration)(Pointer,int) = nullptr;
    unsigned long (*connect)(Pointer,const char *,Handler,Pointer,Pointer,int) = nullptr;
    void (*disconnect)(Pointer,unsigned long) = nullptr;
    Pointer (*view)() = nullptr;
    Pointer (*manager)(Pointer) = nullptr;
    int (*subscribe)(Pointer,const char *) = nullptr;
    void (*load)(Pointer,const char *,const char *) = nullptr;
    void (*evaluate)(Pointer,const char *,long,const char *,const char *,Pointer,Pointer,Pointer) = nullptr;
    Pointer (*value)(Pointer) = nullptr;
    char *(*string)(Pointer) = nullptr;
    void (*release)(Pointer) = nullptr;

    bool loadApi() {
        lib = dlopen("libwebkit2gtk-4.1.so.0",RTLD_NOW|RTLD_LOCAL);
        if (!lib) return false;
#define LINK(field, name) if (!(field = reinterpret_cast<decltype(field)>(dlsym(lib,#name)))) return false
        LINK(init,gtk_init_check);
        LINK(window,gtk_window_new);
        LINK(title,gtk_window_set_title);
        LINK(size,gtk_window_set_default_size);
        LINK(above,gtk_window_set_keep_above);
        LINK(present,gtk_window_present);
        LINK(add,gtk_container_add);
        LINK(show,gtk_widget_show_all);
        LINK(destroy,gtk_widget_destroy);
        LINK(iteration,g_main_context_iteration);
        LINK(connect,g_signal_connect_data);
        LINK(disconnect,g_signal_handler_disconnect);
        LINK(view,webkit_web_view_new);
        LINK(manager,webkit_web_view_get_user_content_manager);
        LINK(subscribe,webkit_user_content_manager_register_script_message_handler);
        LINK(load,webkit_web_view_load_html);
        LINK(evaluate,webkit_web_view_evaluate_javascript);
        LINK(value,webkit_javascript_result_get_js_value);
        LINK(string,jsc_value_to_string);
        LINK(release,g_free);
#undef LINK
        return init(nullptr,nullptr);
    }
};
WebKit kit;
bool ready = false;

class GtkView final : public ToolView {
public:
    void *window = nullptr, *view = nullptr;
    unsigned long subscription = 0;
    Message receive;
    ~GtkView() override { if (window) kit.destroy(window); }
    bool visible() const override { return window != nullptr; }
    void present() override { kit.present(window); }
    void pin(bool pinned) override { kit.above(window,pinned); }
    void evaluate(const std::string &script) override {
        kit.evaluate(view,script.c_str(),-1,nullptr,nullptr,nullptr,nullptr,nullptr);
    }
    static void message(void *,void *result,void *data) {
        auto self = static_cast<GtkView *>(data);
        char *text = kit.string(kit.value(result));
        if (text && self->window) self->receive(text);
        kit.release(text);
    }
    static void closed(void *,void *data) {
        auto &pane = *static_cast<GtkView *>(data);
        kit.disconnect(kit.manager(pane.view),pane.subscription);
        pane.window = nullptr;
    }
};
}
std::unique_ptr<ToolView> ToolView::open(const char *title, const std::string &html, Message message) {
    static const bool usable = kit.loadApi();
    if (!usable) return {};
    ready = true;
    auto pane = std::make_unique<GtkView>();
    pane->receive = std::move(message);
    pane->window = kit.window(0);
    pane->view = kit.view();
    kit.title(pane->window,title);
    kit.size(pane->window,1120,740);
    kit.add(pane->window,pane->view);
    auto manager = kit.manager(pane->view);
    pane->subscription = kit.connect(manager,"script-message-received::kiki",reinterpret_cast<WebKit::Handler>(GtkView::message),pane.get(),nullptr,0);
    if (!kit.subscribe(manager,"kiki")) return {};
    kit.connect(pane->window,"destroy",reinterpret_cast<WebKit::Handler>(GtkView::closed),pane.get(),nullptr,0);
    kit.load(pane->view,html.c_str(),nullptr);
    kit.show(pane->window);
    return pane;
}
void ToolView::pump() {
    if (ready) for (int i=0;i<32 && kit.iteration(nullptr,0);++i) {}
}
} // namespace kiki::lite::ui

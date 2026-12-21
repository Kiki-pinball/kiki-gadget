#include "ToolView.h"
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

@interface KikiToolMessages : NSObject<WKScriptMessageHandler>
@property(copy) void (^receive)(NSString *);
@end
@implementation KikiToolMessages
- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message {
    if (message.frameInfo.mainFrame && [message.body isKindOfClass:NSString.class] && self.receive)
        self.receive(message.body);
}
@end

namespace kiki::lite::ui {
namespace {
class MacView final : public ToolView {
    NSWindow *window_;
    WKWebView *view_;
    KikiToolMessages *messages_;
public:
    MacView(const char *title, const std::string &html, Message message) {
        messages_ = [KikiToolMessages new];
        messages_.receive = ^(NSString *value) { message(value.UTF8String); };
        auto config = [WKWebViewConfiguration new];
        config.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
        [config.userContentController addScriptMessageHandler:messages_ name:@"kiki"];
        const auto rect = NSMakeRect(0,0,1120,740);
        window_ = [[NSWindow alloc] initWithContentRect:rect
            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                      NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
            backing:NSBackingStoreBuffered defer:NO];
        window_.releasedWhenClosed = NO;
        window_.title = [NSString stringWithUTF8String:title];
        view_ = [[WKWebView alloc] initWithFrame:rect configuration:config];
        window_.contentView = view_;
        [window_ center];
        [view_ loadHTMLString:[NSString stringWithUTF8String:html.c_str()] baseURL:nil];
        present();
    }
    ~MacView() override {
        messages_.receive = nil;
        [view_.configuration.userContentController removeScriptMessageHandlerForName:@"kiki"];
        [window_ close];
    }
    void present() override { [window_ makeKeyAndOrderFront:nil]; }
    bool visible() const override { return window_.isVisible || window_.isMiniaturized; }
    void pin(bool pinned) override { window_.level = pinned ? NSFloatingWindowLevel : NSNormalWindowLevel; }
    void evaluate(const std::string &script) override {
        [view_ evaluateJavaScript:[NSString stringWithUTF8String:script.c_str()] completionHandler:nil];
    }
};
}
std::unique_ptr<ToolView> ToolView::open(const char *title, const std::string &html, Message message) {
    return std::make_unique<MacView>(title,html,std::move(message));
}
void ToolView::pump() {} // FLTK already dispatches Cocoa events.
}

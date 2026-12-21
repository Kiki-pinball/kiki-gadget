#include "Wizard.h"
#include <FL/Fl.H>

namespace kiki::lite::ui {
namespace {
constexpr double interval=native::runtime_updates::intervalSeconds, retry=5*60;
}

void Wizard::stopMonitor() {
    Fl::remove_timeout(monitorUpdates,this);
    if (probe_) probe_->task.cancelled=true;
    probe_.reset();
}

void Wizard::scheduleUpdates(double delay) {
    Fl::remove_timeout(monitorUpdates,this);
    if (shown() && !closing_ && (native::pipeline::configured() || actions::runtimeFeedConfigured()))
        Fl::add_timeout(delay,monitorUpdates,this);
}

void Wizard::monitorUpdates(void *data) {
    auto &self=*static_cast<Wizard *>(data);
    if (self.closing_) return;
    // The foreground worker owns the installation while a job is running.
    if (self.job_) { self.scheduleUpdates(5); return; }
    if (self.probe_) {
        if (!self.probe_->finished) { self.scheduleUpdates(.5); return; }
        const auto result=std::move(self.probe_);
        const auto app=actions::availability(result->app);
        const auto runtime=result->runtime.status;
        self.updateNotice(app,runtime);
        const bool failed=(native::pipeline::configured() && app==actions::Availability::Unavailable) ||
                          runtime==actions::RuntimeStatus::Unavailable;
        self.scheduleUpdates(failed ? retry : interval);
        return;
    }
    // No widget or window reference escapes the UI thread. A slow HTTPS
    // request can finish after close or a host change without blocking either.
    auto probe=std::make_shared<UpdateProbe>();
    try {
        std::thread([probe,host=self.host_] {
            try {
                if (native::pipeline::configured())
                    native::pipeline::latest(native::pipeline::Edition::Lite,probe->app,{},probe->task.cancelled);
                if (!probe->task.cancelled)
                    probe->runtime=actions::checkRuntime(host,!probe->app.releasePage.empty(),false,probe->task);
            } catch (...) {
                probe->runtime.status=actions::RuntimeStatus::Unavailable;
            }
            probe->finished=true;
        }).detach();
        self.probe_=std::move(probe);
        self.scheduleUpdates(.5);
    } catch (const std::system_error &) {
        self.scheduleUpdates(retry);
    }
}

void Wizard::updateNotice(actions::Availability app, actions::RuntimeStatus runtime) {
    using actions::RuntimeStatus;
    // Failed checks do not retract a previously confirmed update.
    if (app!=actions::Availability::Unavailable) appPending_=app==actions::Availability::Update;
    if (runtime!=RuntimeStatus::Unavailable)
        runtimePending_=runtime==RuntimeStatus::Update || runtime==RuntimeStatus::NeedsApp;
    const bool available=appPending_ || runtimePending_;
    mainWindow_.updatesAvailable(available);
    if (available) updateBadge_->show();
    else updateBadge_->hide();
    caption_->redraw();
}

void Wizard::syncNotice(Page page) {
    if (job_) { updateBadge_->deactivate(); return; }
    updateBadge_->activate();
    const auto root=host_.hasKiki ? host_.plugins : fs::path{};
    if (root!=monitoredRoot_ || updated_) {
        monitoredRoot_=root;
        stopMonitor();
        runtimeCheck_={};
        updateNotice(actions::Availability::Unavailable,actions::RuntimeStatus::NotInstalled);
        scheduleUpdates(4);
    }
    if (page==Page::Actions) {
        updateNotice(actions::availability(actionBuild_),packageApplied_ ?
            actions::RuntimeStatus::Current : runtimeCheck_.status);
    }
    if (actionFiles_) updateBadge_->deactivate();
}
} // namespace kiki::lite::ui

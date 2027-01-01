#include "Wizard.h"
#include "ErrorLog.h"
#include "Strings.h"
#include "Widgets.h"
#include "Preferences.h"
#include "platform/ImportFile.h"

#include <FL/Fl.H>
#include <FL/Fl_Rect.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/filename.H>
#include <algorithm>
#include <cctype>

namespace kiki::lite::ui {
using namespace native;

std::string showPath(const fs::path &file) { return utf8(io::name(file)); }

fs::path choose(const char *heading, bool folder, const char *filter) {
    Fl_Native_File_Chooser dialog(folder ? Fl_Native_File_Chooser::BROWSE_DIRECTORY
                                         : Fl_Native_File_Chooser::BROWSE_FILE);
    dialog.title(heading);
    if (filter) dialog.filter(filter);
    if (dialog.show() || !dialog.filename()) return {};
    return io::path(wide(dialog.filename()));
}

fs::path chooseSetupPath(Fl_Window &owner, const SetupDialog &dialog) {
    (void)owner;
    std::string filter;
    if (dialog.pattern) filter = std::string(dialog.label) + "\t" + dialog.pattern;
    return choose(dialog.title,dialog.folder,filter.empty() ? nullptr : filter.c_str());
}

bool openFolder(const fs::path &folder) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string uri = "file://";
    for (unsigned char ch : folder.string()) {
        if (std::isalnum(ch) || ch == '/' || ch == '-' || ch == '_' || ch == '.')
            uri += static_cast<char>(ch);
        else {
            uri += '%';
            uri += hex[ch / 16];
            uri += hex[ch % 16];
        }
    }
    return fl_open_uri(uri.c_str()) != 0;
}

Wizard::Wizard() : Wizard(preferenceFile()) {}

Wizard::Wizard(fs::path preferences)
    : Fl_Double_Window(width, height, strings::windowTitle), preferences_(std::move(preferences)) {
    end();
    color(paper);
    box(FL_FLAT_BOX);
    size_range(width, height);
    callback([](Fl_Widget *w, void *) {
        // FLTK sends Cancelled for Escape and Closed for a window close.
        // Leave dialog cancellation to the individual modal windows.
        if (Fl::callback_reason()!=FL_REASON_CANCELLED) static_cast<Wizard *>(w)->close();
    });
    games_ = savedGames(preferences_);
    const bool configured = loadSelection(preferences_, host_);
    if (!configured && !includedPlugins().empty()) host_.tables = preferences_.parent_path() / "Tables";
    go(configured ? Page::Home : Page::Welcome);
}


Wizard::~Wizard() {
#ifdef KIKI_LINUX_UPDATES
    stopLinux();
#endif
    Fl::remove_timeout(watchPlayers, this);
    Fl::remove_timeout(poll, this);
    if (job_) {
        job_->task.cancelled = true;
        if (job_->worker.joinable()) job_->worker.join();
    }
}

namespace {
// Keep the actual widgets alive through resizing, including unfinished text,
// selection and scroll positions. FLTK remembers their original bounds.
class PageGroup final : public Fl_Group {
public:
    PageGroup() : Fl_Group(0,0,width,height) {}
    void resize(int X,int Y,int W,int H) override {
        const auto *base = bounds()+2;
        Fl_Widget::resize(X,Y,W,H);
        const int dx = W-width, dy = H-height;
        // Only list pages need a wider reading area. Other forms retain
        // their designed line lengths, centered below the navigation.
        const int extra = expandAtX ? std::min(dx,300) : 0;
        for (int i=0; i<children(); ++i) {
            const auto &r = base[i];
            int x=r.x(), y=r.y(), w=r.w(), h=r.h();
            if (y<headerHeight) {
                if (w==width) w+=dx;
                else if (x>width/2 && y>1) x+=dx;
                if (h==height) h+=dy;
            } else {
                x+=(dx-extra)/2;
                if (extra && r.x()>=expandAtX) x+=extra;
                else if (extra && r.r()>expandAtX) w+=extra;
                // Center the contents of the detail pane as its frame grows.
                const bool detail=detailColumn && r.x()>detailColumn && r.y()>detailTop &&
                                  r.y()<footer-14;
                if (!expandAtY || detail) y+=dy/2;
                else if (r.y()>=expandAtY) y+=dy;
                else if (r.b()>expandAtY) h+=dy;
            }
            child(i)->resize(X+x,Y+y,w,h);
        }
    }
    int expandAtX=0, expandAtY=0, detailColumn=0, detailTop=0;
};
} // namespace

void Wizard::positionContent() {
    int offset=0;
    if (screen_) screen_->resize(0,offset,w(),h()-offset);
}

void Wizard::resize(int X,int Y,int W,int H) {
    Fl_Double_Window::resize(X,Y,W,H);
    positionContent();
}

void Wizard::go(Page page) {
    if (page == Page::Home && host_.executable.empty()) page = Page::Welcome;
    gameView_ = nullptr;
    if (shown()) cursor(FL_CURSOR_DEFAULT);
    if (screen_) {
        screen_->hide();
        remove(*screen_);
        Fl::delete_widget(screen_);
    }
    begin();
    auto *layout = new PageGroup();
    screen_ = layout;
#if defined(KIKI_LINUX_UPDATES)
    if (page!=Page::Actions && page!=Page::Busy && page!=Page::Error) linuxFiles_.reset();
#endif
#ifdef KIKI_LITE_MEMBER_UPDATES
    if (page != Page::Members && page != Page::Busy && page != Page::Error) memberUpdate_.reset();
#endif
    page_ = page;
    if (page != Page::Error) retry_ = {};
    const auto context = page == Page::Error ? previous_ : page == Page::Busy ? job_->back : page;
    const bool adding = context == Page::Sources || context == Page::Catalog ||
                       context == Page::Review || context == Page::Success || context == Page::Versions;
    const auto tab = context <= Page::ICRecover ? Tab::IC : adding ? Tab::Add : context == Page::Games || context == Page::Game ? Tab::Games : Tab::Setup;
    Click setup, add, showGames, guide, showInsider;
    if (page != Page::Busy) {
        setup = [this] { go(host_.executable.empty() ? Page::Welcome : Page::Home); };
        if (!host_.executable.empty() || !includedPlugins().empty()) {
            add = [this] { go(Page::Sources); };
            showGames = [this] { go(Page::Games); };
        }
        showInsider = [this] { go(Page::IC); };
        guide = [this] { openGuide(); };
    }
    frame(tab,std::move(setup),std::move(add),std::move(showGames),std::move(guide),std::move(showInsider));
#ifdef KIKI_LINUX_UPDATES
    linuxBadge_=button(478,16,102,strings::linuxNotice,[this]{checkLinux();},Style::Primary,Symbol::Download);
    if ((!linuxAppPending_ && !linuxSupportPending_) || job_ || page==Page::Actions) linuxBadge_->hide();
#endif
    switch (page_) {
#ifdef KIKI_LITE_MEMBER_UPDATES
    case Page::Members: membersPage(); break;
#endif
    case Page::Welcome: welcome(); break;
    case Page::Install: install(); break;
    case Page::Folders: folders(); break;
    case Page::Home: home(); break;
    case Page::Update: update(); break;
    case Page::ICNew: case Page::ICEdit: case Page::ICOptions: case Page::ICRecover:
    case Page::Shortcuts:
    case Page::IC: break;
#ifdef KIKI_LINUX_UPDATES
    case Page::Actions: linuxPage(); break;
#else
    case Page::Actions: break;
#endif
    case Page::Versions: versions(); break;
    case Page::Game: // A newly linked or prepared game is already selected.
    case Page::Games: games(); break;
    case Page::Sources: sources(); break;
    case Page::Catalog: catalog(); break;
    case Page::Review: review(); break;
    case Page::Busy: busy(); break;
    case Page::Success: success(); break;
    case Page::Error: error(); break;
    }
    // Put expansion lines through the browser and between adjacent controls.
    if (gameView_) {
        layout->expandAtX=244;
        layout->expandAtY=body+138;
        layout->detailColumn=340;
        layout->detailTop=body;
    } else if (page==Page::Versions) {
        layout->expandAtX=520;
        layout->expandAtY=310;
    } else if (page==Page::Catalog) {
        layout->expandAtX=650;
        layout->expandAtY=body+138;
        layout->detailColumn=450;
        layout->detailTop=body;
    } else if (page==Page::IC) {
        layout->expandAtX=276;
        layout->expandAtY=294;
        layout->detailColumn=343;
        layout->detailTop=216;
    }
    screen_->end();
    end();
    positionContent();
    redraw();
}

void Wizard::save() {
    saved_ = saveSelection(preferences_, host_);
}

void Wizard::back(Page page) {
    button(left,footer,90,strings::back,[this,page] { go(page); },Style::Plain,Symbol::Back);
}

void Wizard::fail(const std::wstring &reason) {
    previous_ = page_;
    problem_ = reason;
    go(Page::Error);
}

void Wizard::error() {
    title(retry_ ? strings::interrupted : strings::attention,
          retry_ ? strings::retryHint : strings::backHint);
    const auto details = utf8(problem_);
    const int boxHeight = retry_ ? 116 : 222;
    panel(left,body,content,boxHeight);
    symbol(left+16,body+(boxHeight-36)/2,Symbol::Error,amber);
    text(left+68,body+9,content-88,boxHeight-18,details,14,ink,false,true)->copy_tooltip(details.c_str());
    if (retry_ && previous_ == Page::Install) {
        text(left,body+137,content,20,strings::installFolder,14,ink,true);
        panel(left,body+166,content,72);
        item(left,body+167,content,Symbol::Folder,utf8(hostFolderName()),
             showPath(parent_ / io::path(hostFolderName())));
    }
    back(previous_);
    if (retry_)
        button(right-142,footer,142,strings::retry,retry_,Style::Primary,Symbol::Retry);
    else if (!host_.executable.empty() && previous_ != Page::Home)
        button(right-163,footer,163,strings::returnToSetup,[this] { go(Page::Home); });
}

void Wizard::close() {
    if (!job_) { hide(); return; }
    closing_ = true;
    job_->task.cancelled = true;
}

void Wizard::start(std::string heading, Page next, Work work) {
    if (job_) return;
    job_ = std::make_unique<Job>();
    auto *job = job_.get();
    job->heading = std::move(heading);
    job->back = page_ == Page::Error ? previous_ : page_;
    job->work = std::move(work);
    job->next = next;
    job->task.update = [job](unsigned percent, const std::wstring &phase, const std::wstring &detail) {
        std::lock_guard lock(job->mutex);
        // Some readers restart their own percentages for each pass. Reserve
        // 100% until the operation returns successfully, including publication.
        percent = std::clamp(percent,job->percent,99u);
        if (job->percent==percent && job->phase==phase && job->detail==detail) return;
        job->changed = Job::Clock::now();
        job->phase = phase;
        job->detail = detail;
        job->percent = percent;
    };
    percent_ = 0;
    phase_ = strings::starting;
    detail_.clear();
    elapsed_.clear();
    waiting_.clear();
    try {
        job->worker = std::thread([job] {
            try {
                job->success = job->work(job->task, job->error);
            } catch (const std::exception &e) {
                errors::record(job->heading.c_str(),e.what());
                job->error = strings::operationFailed + wide(e.what());
            } catch (...) {
                errors::currentException(job->heading.c_str());
                job->error = strings::unexpectedOperation;
            }
            job->finished = true;
        });
    } catch (const std::system_error &e) {
        errors::record("worker startup",e.what());
        job_.reset();
        fail(strings::operationStartFailed + wide(e.what()));
        return;
    }
    go(Page::Busy);
    Fl::add_timeout(0.08, poll, this);
}

void Wizard::refreshProgress(bool complete) {
    using namespace std::chrono;
    auto &job=*job_;
    unsigned percent;
    std::wstring phase, detail;
    Job::Clock::time_point changed;
    {
        std::lock_guard lock(job.mutex);
        percent = complete ? 100 : job.percent;
        phase = job.phase;
        detail = job.detail;
        changed = job.changed;
    }
    const auto now = Job::Clock::now();
    const auto secondsPassed = duration_cast<seconds>(now-job.started).count();
    const auto quiet = duration_cast<seconds>(now-changed).count();
    const auto elapsed = strings::elapsed+std::to_string(secondsPassed/60)+
                         (secondsPassed%60<10 ? ":0" : ":")+std::to_string(secondsPassed%60);
    const bool stopping = job.task.cancelled;
    const std::string waiting = !complete && !stopping && quiet>=8 ?
        strings::waiting+std::to_string(quiet)+" s" : "";
    const std::string message = stopping ? strings::cancelling : complete ? strings::finished :
                                phase.empty() ? strings::starting : utf8(phase);
    const auto current = stopping ? std::string{} : utf8(detail);
    if (percent_==percent && phase_==message && detail_==current && elapsed_==elapsed && waiting_==waiting) return;
    percent_=percent;
    phase_=message;
    detail_=current;
    elapsed_=elapsed;
    waiting_=waiting;
    // Keep the same controls alive through mouse-down and mouse-up.
    phaseText_->copy_label(phase_.c_str());
    detailText_->copy_label(detail_.c_str());
    detailText_->copy_tooltip(detail_.c_str());
    elapsedText_->copy_label(elapsed_.c_str());
    waitingText_->copy_label(waiting_.c_str());
    percentText_->copy_label((std::to_string(percent_)+strings::percentSign).c_str());
    if (stopping || complete) cancel_->hide();
    screen_->redraw();
}

void Wizard::poll(void *data) {
    auto &self = *static_cast<Wizard *>(data);
    auto &job = *self.job_;
    if (!job.finished) {
        self.refreshProgress(false);
        Fl::repeat_timeout(0.10, poll, data);
        return;
    }
    if (job.success && !job.task.cancelled && self.shown() && self.percent_!=100 &&
        Job::Clock::now()-job.started>=std::chrono::milliseconds(500)) {
        self.refreshProgress(true);
        Fl::repeat_timeout(0.25,poll,data);
        return;
    }
    job.worker.join();
    auto completed = std::move(self.job_);
#ifdef KIKI_KIT_UPDATES
    if (completed->task.restarted) { self.hide(); return; }
#endif
    if (self.closing_) { self.hide(); return; }
    if (completed->success) {
        if (completed->next == Page::Versions && self.candidates_.size() == 1) {
            self.linkGame(self.candidates_.front());
            return;
        }
        if (completed->next == Page::Home) self.save();
#ifdef KIKI_LINUX_UPDATES
        if (completed->next == Page::Home) {
            self.stopLinux();
            self.scheduleLinux(4);
        }
#endif
        if (completed->next == Page::Success) {
            self.request_.key.clear();
            self.gameSaved_ = rememberGame(self.preferences_,self.table_);
            self.games_ = savedGames(self.preferences_);
            if (!self.gameSaved_) self.games_.insert(self.games_.begin(),self.table_);
            self.selection_ = 0;
        }
        self.go(completed->next);
    } else if (completed->task.cancelled) {
        self.go(completed->back);
    } else {
        self.previous_ = completed->back;
        self.problem_ = completed->error;
        if (completed->task.downloadInterrupted || completed->task.offerPinnedHost) {
            self.retry_ = [&self, heading = completed->heading, next = completed->next,
                           work = std::move(completed->work)] {
                self.start(heading,next,work);
            };
        }
        self.go(Page::Error);
    }
}

void Wizard::busy() {
    title(job_->heading,strings::cancelHint);
    panel(left,body,content,108);
    symbol(left+16,body+35,Symbol::Install);
    phaseText_ = text(left+68,body+14,content-84,40,phase_,16,ink,true,true);
    detailText_ = text(left+68,body+56,content-84,33,detail_,14,muted);
    bar(body+133,percent_);
    percentText_ = text(left,body+154,75,28,std::to_string(percent_)+strings::percentSign,17,lime,true);
    waitingText_ = text(left+80,body+154,content-240,28,waiting_,14,amber);
    elapsedText_ = text(right-126,body+154,126,28,elapsed_,14,muted);
    cancel_ = button(right-114,footer,114,strings::cancel,[this] { job_->task.cancelled = true; });
}
} // namespace kiki::lite::ui

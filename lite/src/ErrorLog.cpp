#include "ErrorLog.h"
#include "Preferences.h"
#include <FL/Fl.H>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <fcntl.h>
#include <unistd.h>

namespace kiki::lite::errors {
namespace {
fs::path destinations[2];
std::atomic<const char *> activity{"startup"};
decltype(Fl::fatal) originalFatal;
decltype(Fl::error) originalError;

// Keep the failure path independent of the UI, settings writer and logger
// locks. Each record is one bounded append, including for a Run ROM child.
bool append(const fs::path &path,const char *line,size_t length) noexcept {
    if (path.empty()) return false;
    const int file=open(path.c_str(),O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    if (file<0) return false;
    const bool ok=write(file,line,length)==static_cast<ssize_t>(length);
    close(file);
    return ok;
}

Location writeRecord(const char *source,const char *detail) noexcept {
    char stamp[32]{}, line[1536]{};
    const auto now=std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now,&utc);
    std::strftime(stamp,sizeof(stamp),"%Y-%m-%dT%H:%M:%SZ",&utc);
    const auto pid=getpid();
    const auto tid=0;
    std::snprintf(line,sizeof(line)-1,"%s pid=%lu tid=%lu [%.64s] %.128s: %.1152s",
                  stamp,static_cast<unsigned long>(pid),static_cast<unsigned long>(tid),
                  activity.load(),source,detail ? detail : "");
    size_t length=std::strlen(line);
    for (size_t i=0;i<length;++i) if (line[i]=='\r' || line[i]=='\n') line[i]=' ';
    line[length++]='\n';
    if (append(destinations[0],line,length)) return Location::Portable;
    if (append(destinations[1],line,length)) return Location::Temporary;
    return Location::Unavailable;
}


template<bool Fatal>
void toolkitError(const char *format,...) {
    char message[1024]{};
    va_list args;
    va_start(args,format);
    std::vsnprintf(message,sizeof(message),format,args);
    va_end(args);
    record(Fatal ? "FLTK fatal" : "FLTK error",message);
    (Fatal ? originalFatal : originalError)("%s",message);
}
} // namespace

void context(const char *name) noexcept { activity.store(name); }

void record(const char *source,const char *detail) noexcept {
    writeRecord(source,detail);
}

Location currentException(const char *source) noexcept {
    try {
        if (auto error=std::current_exception()) std::rethrow_exception(error);
        return writeRecord(source,"no active exception");
    } catch (const std::exception &e) {
        return writeRecord(source,e.what());
    } catch (...) {
        return writeRecord(source,"unknown C++ exception");
    }
}

void install() noexcept {
    try {
        auto folder=preferenceFile().parent_path();
        if (folder.is_absolute()) destinations[0]=folder/fileName;
    } catch (...) {}
    try {
        destinations[1]=fs::temp_directory_path()/fileName;
    } catch (...) {}
    std::set_terminate([] {
        currentException("std::terminate");
        std::_Exit(EXIT_FAILURE);
    });
    originalFatal=Fl::fatal;
    originalError=Fl::error;
    Fl::fatal=toolkitError<true>;
    Fl::error=toolkitError<false>;
}
} // namespace kiki::lite::errors

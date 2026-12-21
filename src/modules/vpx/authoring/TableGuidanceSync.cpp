#include "TableGuidanceSync.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/PortableEnvironment.h"
#include <thread>

namespace kiki::native::workshop_sync {
namespace {
void fetch(Result &result) {
    using namespace download_detail;
    namespace guidance = gadget::workshop;
    constexpr wchar_t url[] = L"https://kiki-pinball.com/content/table-guidance.json";
    InternetHandle session, connection, request;
    HttpExchange options;
    options.followRedirects = false;
    options.manageCookiesManually = true;
    options.headers = {L"Accept: application/json", L"Cache-Control: no-cache"};
    std::string bytes, detail;
    if (!exchange(url, options, &session, &connection, &request, nullptr, &result.error) ||
        !readBody(request.value, guidance::kMaximumLibraryBytes, &bytes, &result.error)) {
        if (result.error.empty()) result.error = L"Guidance is unavailable.";
        return;
    }
    if (!guidance::decodePublication(bytes, &result.publication, &detail)) result.error = wide(detail);
}
}
std::shared_ptr<Result> begin() {
    auto result=std::make_shared<Result>();
    std::thread([result]{
        try {fetch(*result);} catch (...) {result->error=L"Could not check shared guidance. Keeping the saved library.";}
        result->done.store(true,std::memory_order_release);
    }).detach();
    return result;
}
}

#include "Transfer.h"
#include "Progress.h"
#include "PublicRelease.h"
#include "Strings.h"
#include "Platform.h"
#include "modules/game_import/package/PackageDetail.h"
#include "modules/vpx/setup/VpxRelease.h"

#include <curl/curl.h>
#include <openssl/evp.h>

#include <array>
#include <memory>

namespace kiki::lite::platform {
namespace {
using namespace native;

struct Transfer {
    Task &task;
    const wchar_t *label;
    std::uint64_t expected;
    unsigned share;
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash{EVP_MD_CTX_new(), EVP_MD_CTX_free};
    io::File output{};
    std::uint64_t received = 0;
    unsigned last = 0;
    std::uint64_t lastBytes = 0;

    static std::size_t write(char *data, std::size_t size, std::size_t count, void *opaque) noexcept {
        auto &self = *static_cast<Transfer *>(opaque);
        const auto bytes = size * count;
        if (self.task.cancelled || bytes > self.expected - self.received ||
            EVP_DigestUpdate(self.hash.get(), data, bytes) != 1 || !self.output.write(data, bytes))
            return 0;
        self.received += bytes;
        const auto percent = lite::progress::span(0,self.share,self.received,self.expected);
        if (percent != self.last || self.received-self.lastBytes >= 256*1024) {
            self.last = percent;
            self.lastBytes = self.received;
            try { self.task.report(percent,self.label,lite::progress::bytes(self.received,self.expected)); }
            catch (...) { return 0; }
        }
        return bytes;
    }

    static int progress(void *opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
        return static_cast<Transfer *>(opaque)->task.cancelled ? 1 : 0;
    }

    bool fetch(const std::string &url, const fs::path &path, const EVP_MD *algorithm,
               const std::string &digest, std::wstring &error) {
        static const auto ready = curl_global_init(CURL_GLOBAL_DEFAULT);
        std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(
            ready == CURLE_OK ? curl_easy_init() : nullptr, curl_easy_cleanup);
        auto *curl = handle.get();
        if (!curl || !expected || !hash || EVP_DigestInit_ex(hash.get(), algorithm, nullptr) != 1 ||
            !output.create(io::name(path))) {
            error = strings::downloadError;
            return false;
        }
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
        curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 90L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "Kiki-Gadget-Lite");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &Transfer::write);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, this);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &Transfer::progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, this);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        task.report(0, label);
        const auto result = curl_easy_perform(curl);
        if (task.cancelled) { error = strings::downloadCancelled; return false; }
        if (result == CURLE_COULDNT_RESOLVE_HOST || result == CURLE_COULDNT_RESOLVE_PROXY) {
            task.downloadInterrupted = true;
            error = strings::dns;
            return false;
        }
        if (result != CURLE_OK) {
            error = strings::transferError + wide(curl_easy_strerror(result));
            return false;
        }
        std::array<unsigned char, EVP_MAX_MD_SIZE> computed{};
        unsigned length = 0;
        if (received != expected || EVP_DigestFinal_ex(hash.get(), computed.data(), &length) != 1 ||
            package::detail::hex(computed.data(), length) != digest) {
            error = strings::checksumError;
            return false;
        }
        if (!output.flush()) { error = strings::saveError; return false; }
        return true;
    }
};
} // namespace

bool publicMetadata(const char *url, std::string &data) {
    static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(
        init == CURLE_OK ? curl_easy_init() : nullptr, curl_easy_cleanup);
    auto *curl = handle.get();
    if (!curl) return false;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Kiki-Gadget-Lite");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](char *p,size_t size,size_t count,void *out) noexcept -> size_t {
        auto &buffer = *static_cast<std::string *>(out);
        if (!size || count > (metadataLimit-buffer.size())/size) return 0;
        try { buffer.append(p,size*count); } catch (...) { return 0; }
        return size*count;
    });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &data);
    return curl_easy_perform(curl) == CURLE_OK;
}

bool publicPackage(const ReleaseAsset &asset, const fs::path &path, Task &task, std::wstring &error) {
    Transfer package{task, strings::gettingRelease, asset.bytes, 80};
    return package.fetch(asset.url, path, EVP_sha256(), asset.digest, error);
}

bool transferCard(const Image &image, const fs::path &file, Task &task, std::wstring &error) {
    Transfer card{task, strings::downloadingCard, image.bytes, 40};
    return card.fetch(utf8(image.url), file, EVP_sha1(), image.sha1Hex, error);
}

bool downloadHost(const std::wstring &name, std::uint64_t bytes, const char *sha256,
                  const fs::path &path, Task &task, std::wstring &error) {
    Transfer host{task, strings::downloadingVpx, bytes, 80};
    return host.fetch(utf8(visual_pinball_update::hostUrl(name)), path, EVP_sha256(), sha256, error);
}
} // namespace kiki::lite::platform

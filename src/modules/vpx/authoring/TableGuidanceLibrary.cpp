#include "TableGuidanceLibrary.h"
#include "core/Json.h"
#include "core/SignedUpdateContract.h"
#include <algorithm>

namespace kiki::gadget::workshop {
namespace {
using kiki::native::json::Value;
std::string field(const Value &value, const char *key) {
    const auto *item = value.find(key);
    return item && item->isString() ? item->string() : std::string();
}
bool fail(std::string *error, const char *message) { if (error) *error = message; return false; }
bool label(const std::string &value, size_t limit = 256) {
    return !value.empty() && value.size() <= limit && std::none_of(value.begin(),value.end(),[](unsigned char c){return c < 32;});
}
bool sourcePath(const std::string &path) {
    return label(path) && path.front() != '/' && path.find_first_of(":\\") == path.npos &&
        path != ".." && path.find("../") == path.npos && path.find("/..") == path.npos;
}
}
bool decodePublication(const std::string &bytes, Publication *out, std::string *error) {
    using namespace kiki::native;
    Value root;
    if (!json::parse(bytes,&root,error,kMaximumLibraryBytes)) return false;
    std::uint64_t version=0;
    const auto *v=root.find("version"), *topics=root.find("topics");
    Publication result;
    result.publishedAt=field(root,"publishedAt"); result.publishedBy=field(root,"publishedBy"); result.changeSummary=field(root,"changeSummary");
    if (field(root,"schema")!="gadget-table-guidance/v1" || !v || !v->unsignedInteger(&version) || version<1 || version>999999 ||
        !label(result.publishedAt,64) || !label(result.publishedBy) || !label(result.changeSummary,2048) ||
        !topics || !topics->isArray() || topics->array().empty() || topics->array().size()>128)
        return fail(error,"This guidance publication has an unsupported or incomplete format.");
    std::set<std::string> ids;
    for (const auto &row:topics->array()) {
        Guidance entry{field(row,"id"),field(row,"title"),field(row,"category"),field(row,"source"),field(row,"revision"),field(row,"summary"),field(row,"text"),field(row,"exampleSource"),field(row,"exampleCode"),field(row,"exampleNote")};
        if (entry.id == "startup" || !label(entry.id,64) || entry.id.front() == '-' || entry.id.back() == '-' ||
            entry.id.find("--") != entry.id.npos || entry.exampleNote.find('\0') != entry.exampleNote.npos ||
            (!entry.exampleSource.empty() && entry.exampleCode.empty()) || !std::all_of(entry.id.begin(),entry.id.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';}) ||
            !ids.insert(entry.id).second || !label(entry.title) || !label(entry.category) || !sourcePath(entry.source) ||
            !label(entry.summary,2048) || entry.text.empty() || entry.text.find('\0')!=entry.text.npos || entry.exampleCode.find('\0')!=entry.exampleCode.npos ||
            entry.text!=normalizeText(entry.text) || entry.exampleCode!=normalizeText(entry.exampleCode) ||
            (!entry.exampleSource.empty() && !sourcePath(entry.exampleSource)))
            return fail(error,"The guidance publication contains an invalid or duplicate topic.");
        std::string hash;
        if (!update::sha256Bytes(entry.text+"\n"+entry.exampleSource+"\n"+entry.exampleCode+"\n"+entry.exampleNote,&hash) || entry.revision!=hash.substr(0,12))
            return fail(error,"A guidance topic does not match its recorded revision.");
        result.topics.push_back(std::move(entry));
    }
    if (!ids.count(field(root,"start")))
        return fail(error,"The starting guide is missing.");
    result.version=static_cast<unsigned>(version); result.bytes=bytes;
    if (!update::sha256Bytes(bytes,&result.digest)) return fail(error,"Windows could not verify the guidance publication.");
    *out=std::move(result); return true;
}
bool canReplace(const Publication &current, const Publication &next, std::string *error) {
    if (next.version < current.version) return fail(error,"The website lists an older publication. Keeping the saved version.");
    if (next.version == current.version && next.digest != current.digest)
        return fail(error,"A published version was changed in place. Publish a new version; the saved copy is unchanged.");
    return true;
}
}

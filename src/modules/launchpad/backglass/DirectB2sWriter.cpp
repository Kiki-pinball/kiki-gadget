#define WIN32_LEAN_AND_MEAN
#include "DirectB2sWriter.h"

#include "modules/updates/publisher/Publisher.h"

#include <windows.h>

#include <objbase.h>

#include <cwctype>

namespace kiki::native::backglass {
namespace {

/* Below MinimumDirectB2SVersion would be refused; above the installed
 * server's version would be refused too. "1.2" sits under every 2.x server
 * and above the 1.0 floor, so it passes everywhere. */
constexpr char kFormatVersion[] = "1.2";

/* 3 = solid state with a display, which is what every Kiki machine is.
 * Purely descriptive: B2SData.TableType is stored and never acted on. */
constexpr char kTableType[] = "3";

/* eDMDType::NoB2SDMD. Modern Sterns put their LCD in its own panel below the
 * translite, so B2S must not paint a DMD region onto the glass. */
constexpr char kDmdType[] = "1";

void appendAttribute(std::string *out, const char *name, const std::string &value) {
    out->append(" ");
    out->append(name);
    out->append("=\"");
    for (char character : value) {
        switch (character) {
            case '&': out->append("&amp;"); break;
            case '<': out->append("&lt;"); break;
            case '>': out->append("&gt;"); break;
            case '"': out->append("&quot;"); break;
            default: out->push_back(character); break;
        }
    }
    out->append("\"");
}

/* One self-closing element with a single Value attribute, which is the shape
 * of nearly every node in this format. */
void appendValueElement(std::string *out, const char *name, const std::string &value) {
    out->append("  <");
    out->append(name);
    appendAttribute(out, "Value", value);
    out->append(" />\r\n");
}

void appendOptionalValueElement(std::string *out, const char *name,
                                const std::wstring &value) {
    if (value.empty()) return;
    appendValueElement(out, name, kiki::publisher::utf8(value));
}

}  // namespace

std::string writeDirectB2s(const BackglassDocument &document) {
    if (document.backglassPng.empty()) return {};

    std::string out;
    /* Reserve for the base64 expansion up front: these payloads run to several
     * megabytes and the reallocation churn is otherwise noticeable. */
    out.reserve((document.backglassPng.size() + document.thumbnailPng.size()) /
                    3 * 4 + 4096);

    out.append("<DirectB2SData");
    appendAttribute(&out, "Version", kFormatVersion);
    out.append(">\r\n");

    appendValueElement(&out, "Name", kiki::publisher::utf8(document.name));
    appendValueElement(&out, "TableType", kTableType);
    appendValueElement(&out, "DMDType", kDmdType);

    out.append("  <DMDDefaultLocation");
    appendAttribute(&out, "LocX", "0");
    appendAttribute(&out, "LocY", "0");
    out.append(" />\r\n");

    /* No grill inside a translite scan. The companion "Small" attribute is
     * only read when this is greater than zero, so it is left out. */
    appendValueElement(&out, "GrillHeight", "0");
    appendValueElement(&out, "DualBackglass", "0");

    appendOptionalValueElement(&out, "ProjectGUID", document.projectGuid);
    appendOptionalValueElement(&out, "ProjectGUID2", document.projectGuid2);
    appendOptionalValueElement(&out, "AssemblyGUID", document.assemblyGuid);

    appendValueElement(&out, "VSName", kiki::publisher::utf8(document.name));
    appendValueElement(&out, "DualMode", "0");
    appendValueElement(&out, "CommType", "1");
    appendValueElement(&out, "DestType", "1");
    appendValueElement(&out, "NumberOfPlayers", "4");
    appendValueElement(&out, "B2SDataCount", "0");
    appendValueElement(&out, "ReelType", "");
    appendValueElement(&out, "UseDream7LEDs", "1");
    appendValueElement(&out, "D7Glow", "0");
    appendValueElement(&out, "D7Thickness", "0");
    appendValueElement(&out, "D7Shear", "0");
    appendValueElement(&out, "ReelColor", "");
    appendValueElement(&out, "ReelRollingDirection", "0");
    appendValueElement(&out, "ReelRollingInterval", "0");
    appendValueElement(&out, "ReelIntermediateImageCount", "0");

    /* The parser guards each of these, but the Designer writes them and an
     * explicit empty node keeps the file round-trippable through it. */
    out.append("  <Animations />\r\n");
    out.append("  <Scores />\r\n");
    out.append("  <Illumination />\r\n");
    out.append("  <Sounds />\r\n");

    out.append("  <Images>\r\n");
    out.append("    <BackglassImage");
    appendAttribute(&out, "Value", kiki::publisher::base64(document.backglassPng));
    out.append(" />\r\n");
    if (!document.thumbnailPng.empty()) {
        out.append("    <ThumbnailImage");
        appendAttribute(&out, "Value",
                        kiki::publisher::base64(document.thumbnailPng));
        out.append(" />\r\n");
    }
    out.append("  </Images>\r\n");

    out.append("</DirectB2SData>\r\n");
    return out;
}

std::wstring newDocumentGuid() {
    GUID guid{};
    if (FAILED(CoCreateGuid(&guid))) return {};
    wchar_t text[40]{};
    if (StringFromGUID2(guid, text, 40) == 0) return {};
    /* StringFromGUID2 brackets the value; the Designer's spelling is bare and
     * upper case. */
    std::wstring value(text);
    if (value.size() >= 2 && value.front() == L'{' && value.back() == L'}')
        value = value.substr(1, value.size() - 2);
    for (wchar_t &character : value)
        character = static_cast<wchar_t>(std::towupper(character));
    return value;
}

}  // namespace kiki::native::backglass

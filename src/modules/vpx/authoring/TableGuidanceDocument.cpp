#include "TableGuidanceDocument.h"
#include "TableGuidanceDocumentAssets.h"
#include "core/Json.h"
#include "platform/windows/style/Style.h"
#include <cstdio>

namespace kiki::native::workshop_document {
namespace {
std::string color(COLORREF value) {
    char result[8]{};
    std::snprintf(result, sizeof(result), "#%02x%02x%02x", GetRValue(value), GetGValue(value), GetBValue(value));
    return result;
}
std::string scriptJson(const json::Value &value) {
    const auto encoded = json::encode(value);
    std::string result;
    for (const char ch : encoded) {
        if (ch == '<') result += "\\u003c";
        else if (ch == '>') result += "\\u003e";
        else if (ch == '&') result += "\\u0026";
        else result += ch;
    }
    return result;
}
std::string scriptString(const std::string &value) { return scriptJson(json::Value(value)); }
std::string font(const wchar_t *value) { return std::string(value, value + wcslen(value)); }
}
std::string topic(const gadget::workshop::Guidance &entry, bool code,
                  const tool_theme::Theme &theme) {
    const auto path = code && !entry.exampleSource.empty() ? entry.exampleSource : entry.source;
    auto result=html(code ? gadget::workshop::exampleCode(entry) : entry.text,code && !entry.exampleSource.empty(),theme,path);
    const json::Value data(json::Value::Object{
        {"title",json::Value(entry.title)}, {"category",json::Value(entry.category)},
        {"summary",json::Value(entry.summary)}, {"path",json::Value(path)},
        {"code",json::Value(code)}, {"note",json::Value(code ? entry.exampleNote : "")}});
    result.insert(result.find("window.workshopSource="),"window.workshopTopic="+scriptJson(data)+";");
    return result;
}
std::string html(const std::string &source, bool code, const tool_theme::Theme &theme, const std::string &sourcePath) {
    const std::string styles = ":root{--page:" + color(theme.background) + ";--panel:" + color(theme.panel) +
        ";--text:" + color(theme.text) + ";--muted:" + color(theme.muted) + ";--edge:" + color(theme.edge) +
        ";--accent:" + color(theme.accent) + ";--string:" + color(ui_style::color::success) +
        ";--number:" + color(ui_style::color::warning) + ";--body:'" + font(ui_style::font::bodyFace) +
        "';--code:'" + font(ui_style::font::fixedFace) + "';color-scheme:dark;}";
    return "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'\">"
        "<title>Workshop guidance</title><style>" + styles + R"CSS(
*{box-sizing:border-box}html{background:var(--page);color:var(--text);font:15px/1.7 var(--body);scrollbar-width:thin;scrollbar-color:var(--muted) transparent}
body{margin:0;padding:20px 28px 40px}main{max-width:78ch;margin:auto;overflow-wrap:anywhere}
h1,h2,h3,h4{line-height:1.3;letter-spacing:-.02em}h1{font-size:1.85rem;margin:0 0 1rem}h2{font-size:1.35rem;margin:2rem 0 .65rem;padding-bottom:.4rem;border-bottom:1px solid var(--edge)}h3{font-size:1.1rem;margin:1.5rem 0 .4rem}
p{margin:.7rem 0 1rem}strong{font-weight:650}ul,ol{padding-left:1.5rem}li{padding:.15rem 0}li>p{margin:.2rem 0}
blockquote{margin:1rem 0;padding:.25rem 1rem;border-left:3px solid var(--accent);background:var(--panel)}
code{font-family:var(--code);font-size:.92em;color:var(--number)}p code,li code,td code{padding:.12rem .3rem;border-radius:4px;background:var(--panel)}
pre{margin:1rem 0;padding:18px;border:1px solid var(--edge);border-radius:10px;background:var(--panel);white-space:pre-wrap;overflow-wrap:anywhere;tab-size:4;line-height:1.6}pre code{color:var(--text)}
table{width:100%;border-collapse:collapse;margin:1.2rem 0;font-size:.92rem;table-layout:fixed}th,td{padding:.65rem .75rem;text-align:left;vertical-align:top;border:1px solid var(--edge)}th{background:var(--panel);font-weight:650}
.reference{color:var(--accent)}a.reference{text-decoration:underline;text-underline-offset:3px}a.reference:hover{color:var(--text)}a.reference:focus-visible{outline:2px solid var(--accent);outline-offset:3px}.empty{color:var(--muted);padding:2rem 0}.hljs-keyword,.hljs-selector-tag,.hljs-built_in{color:var(--accent);font-weight:600}.hljs-string,.hljs-attr{color:var(--string)}.hljs-number,.hljs-literal,.hljs-title{color:var(--number)}.hljs-comment{color:var(--muted);font-style:italic}
hr{border:0;border-top:1px solid var(--edge);margin:2rem 0}::selection{background:var(--edge)}
@media(max-width:600px){body{padding:16px}h1{font-size:1.5rem}th,td{padding:.4rem}pre{padding:12px}}
)CSS" + "</style></head><body><main id='content'></main><script>" + libraries +
        "</script><script>window.workshopSource=" + scriptString(source) + ";window.workshopCode=" + (code ? "true" : "false") +
        ";window.workshopLanguage=" + scriptString(sourcePath.size() >= 5 && sourcePath.substr(sourcePath.size()-5) == ".json" ? "json" : "vbscript") + ";window.workshopBase=" + scriptString("https://github.com/Kiki-pinball/kiki-gadget/blob/main/" + sourcePath) + ";</script><script>" + renderer + "</script></body></html>";
}
}

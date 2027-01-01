#include "ReleaseNotesModel.h"

#include <iostream>

#define CHECK(test) do { if (!(test)) { std::cerr << "Release notes check failed on line " << __LINE__ << '\n'; return 1; } } while (false)

int main() {
    using namespace kiki::native::release_notes;
    const auto first = markerName(L"gadget.exe", L"1.0.2");
    CHECK(first == markerName(L"gadget.exe", L"1.0.2"));
    CHECK(first != markerName(L"gadget.exe", L"1.0.3"));
    CHECK(first != markerName(L"other.exe", L"1.0.2"));
    CHECK(shouldShow(false, false, true, false));
    CHECK(!shouldShow(false, true, true, false));
    CHECK(!shouldShow(false, false, false, false));
    CHECK(!shouldShow(false, false, true, true));
    CHECK(shouldShow(true, true, true, false));
    CHECK(initialInstall(false, false, false));
    CHECK(!initialInstall(true, false, false));
    CHECK(!initialInstall(false, true, false));
    CHECK(!initialInstall(false, false, true));
    CHECK(shouldShow(true, true, false, false));

    auto content = select(L"2", L"## Library", L"## Edition", L"2\r\nBrief", L"Fallback");
    CHECK(content.text == L"## Edition\n\n## Library" && content.matchingReceipt);
    content = select(L"2", L"## Library", {}, {}, L"Fallback");
    CHECK(content.text == L"## Library" && !content.matchingReceipt);
    content = select(L"2", {}, {}, L"1\nOld notes", L"Fallback");
    CHECK(content.text == L"Fallback" && !content.matchingReceipt);
    content = select(L"2", {}, {}, L"2\nOlder updater", L"Fallback");
    CHECK(content.text == L"Older updater" && content.matchingReceipt);
    CHECK(select(L"2", {}, {}, L"Plain text", L"Fallback").text == L"Plain text");
    CHECK(select(L"2", {}, {}, L"2\n", L"Fallback").text == L"Fallback");

    const auto page=document("<style>/*KIKI_THEME*/</style><main><!--KIKI_NOTES--></main>",
                             "A & B </main><script>alert(1)</script>", "--accent:#123456;");
    CHECK(page.find("<script>") == std::string::npos);
    CHECK(page.find("A &amp; B &lt;/main&gt;") != std::string::npos);
    CHECK(page.find("--accent:#123456;") != std::string::npos);
    CHECK(document("missing", "x", "y").empty());
    return 0;
}

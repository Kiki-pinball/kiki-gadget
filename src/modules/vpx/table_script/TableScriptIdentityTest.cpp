#include "TableScript.h"
#include <iostream>

using kiki::native::table_script::scriptProfile;

int main() {
    int failures = 0;
    auto check = [&](const char *name, const std::string &script, bool declared, const std::string &profile = {}) {
        const auto found = scriptProfile(script);
        if (found.declared != declared || found.profile != profile) {
            std::cerr << "Unexpected script identity for " << name << '\n';
            ++failures;
        }
    };
    check("comments and strings", "Rem LoadKiki X\n' t.ProfileId = X\nMsgBox \"LoadKiki\"\nDim LoadKikiDone", false);
    check("BOM, aliases and case", "\xEF\xBB\xBF" "Const A = \"TEST/1.0\"\r\nConst B = a\r\nCall LoAdKiKi(b) ' ok", true, "TEST/1.0");
    check("assignment", "obj.ProfileId = \"TEST/1.2.3.4\"", true, "TEST/1.2.3.4");
    check("conflict", "LoadKiki \"A/1.0\"\nobj.ProfileId = \"B/1.0\"", true);
    check("conditional", "If x Then obj. ProfileId = \"A/1.0\"", true);
    check("cycle", "Const A=B\nConst B=A\nLoadKiki A", true);
    check("invalid version", "LoadKiki \"TEST/1.\"", true);
    check("long line", "LoadKiki \"" + std::string(1024 * 1024, 'a') + "\"", true);
    check("oversized", std::string(4 * 1024 * 1024 + 1, ' '), true);
    return failures ? 1 : 0;
}

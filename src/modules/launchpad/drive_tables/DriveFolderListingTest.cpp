// Drive folder matching with the public edition's empty remaster table.
#include "DriveFolderListing.h"

#include <cstdio>

namespace drive = kiki::native::drive_tables;

namespace {

int failures = 0;

void expect(int actual, int wanted, const char *what) {
    if (actual != wanted) {
        std::fprintf(stderr, "FAIL: %s (%d, wanted %d)\n", what, actual, wanted);
        ++failures;
    }
}

}  // namespace

int main() {
    const drive::GameKey older{L"AC/DC", L"Pro", 2012, L""};
    expect(drive::folderMatchScore(L"ACDC Pro (2012)", older), 90, "separator dropped, year matches");
    expect(drive::folderMatchScore(L"AC DC Pro", older), 80, "separator as a space");
    expect(drive::folderMatchScore(L"AC-DC Pre", older), 40, "another edition");

    const drive::GameKey deadpool{L"Deadpool", L"LE", 2018, L"deadpool_le"};
    expect(drive::folderMatchScore(L"Deadpool LE (Stern 2018)", deadpool), 100, "exact Stern label");
    expect(drive::folderMatchScore(L"Deadpool Pro", deadpool), 40, "other edition");
    expect(drive::folderMatchScore(L"Dead Pool LE", deadpool), 80, "split title");

    const drive::GameKey dnd{L"Dungeons & Dragons: The Tyrant's Eye", L"LE", 2024, L""};
    expect(drive::folderMatchScore(L"Dungeons and Dragons LE", dnd), 70, "title before the colon");

    const drive::GameKey bond{L"James Bond 007 60th Anniversary", L"LE", 2023, L""};
    expect(drive::folderMatchScore(L"James Bond 60th", bond), 45, "informal folder name");

    const drive::GameKey venom{L"Venom", L"LE", 2023, L"venom_le"};
    expect(drive::folderMatchScore(L"Venom Remastered LE", venom), 0, "different title");
    return failures == 0 ? 0 : 1;
}

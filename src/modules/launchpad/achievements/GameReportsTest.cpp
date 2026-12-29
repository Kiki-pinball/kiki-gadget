#include "GameReports.h"
#include <cstdio>

int main() {
    using kiki::native::achievements::gameReports;
    const auto data=gameReports(
        "DEMO_PRE\treported\t45820\tgame-1\t4\t2\t1789012345\n"
        "DEMO_PRE\tfinal\t18446744073709551615\tgame-2\t2\t3\t1789012354\n"
        "DEMO_PRE\taborted\t1200\tgame-3\t1\t1\t1789012357\n"
        "DEMO_PRE\tscore\t1000000\n"
        "DEMO_PRE\taward\tFIRST_BALL\n"
        "DEMO_PRE\treported\t400\tgame-4\t0\t1\t1789012345\n"
        "DEMO_PRE\tfinal\t400\tgame-5\t5\t1\t1789012345\n"
        "DEMO_PRE\tscore\t18446744073709551616\n"
        "DEMO_PRE\tfinal\t890\n"
        "bad\n");
    if (data.size()!=5 || data[0].game!="DEMO PRE" || data[0].slot!=4 ||
        data[0].ball!=2 || data[0].state!="reported" || data[0].score()!="45,820" ||
        data[1].score()!="18,446,744,073,709,551,615" || data[1].slot!=2 ||
        data[2].state!="aborted" || data[3].score()!="1,000,000" ||
        data[4].value!="FIRST BALL" || data[4].key!="FIRST_BALL" || data[4].model!="DEMO_PRE" ||
        !data[1].key.empty() || data[1].model!="DEMO_PRE" || !gameReports("").empty()) return 1;
    const auto timed=gameReports("DEMO_LE\taward\tBALL\t1789012345\n"
                                 "DEMO_LE\taward\tINVALID\txyz\n"
                                 "DEMO_LE\taward\tEMPTY\t0\n"
                                 "DEMO_LE\tscore\t200\t123\n");
    if (timed.size()!=1 || timed.front().when!=1789012345 || timed.front().key!="BALL") return 2;
    std::puts("PASS: game reports, earned keys, slots, partial and final scores");
}

// Tests for PortalJoin (src/game/portal_join.h).
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/portal_join_test.cpp -o portal_join_test && ./portal_join_test
#include "portal_join.h"

#include <cstdio>
#include <cstdlib>

using namespace PortalJoin;

static int g_failed = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool d(double extra, double toPortal, uint32_t ms, bool dedicated = false)
{
    return drop(Look{extra, toPortal, ms, dedicated});
}

int main()
{
    // drop(): the old rule plus the commit radius and the dedicated trip
    CHECK(!d(50, 200, 60000));          // small detour: keep
    CHECK(!d(90, 200, 60000));          // at the threshold: keep
    CHECK(!d(120, 200, 10000));         // too big, not for long: keep
    CHECK(d(120, 200, 16000));          // too big for 16 s, far from the portal: drop
    CHECK(!d(133, 80, 60000));          // the A4 case: 133 tiles, 80 from portal 6: finish it
    CHECK(!d(300, 10, 600000));         // on the portal: never
    CHECK(d(300, 81, 20000));           // just outside the commit radius
    CHECK(!d(455, 840, 600000, true));  // a trip armed on purpose is not dropped for the detour

    CHECK(!d(455, 81, 600000, true));   // dedicated: never dropped for the detour, outside the commit radius too
    CHECK(!d(455, 80, 600000, true));   // dedicated at exactly the commit radius
    CHECK(!d(455, 80, 600000));         // the commit radius is inclusive (kCommitTiles)
    const Goal noGain[] = {{900, 900}, {900, 900}, {900, 900}};     // the same way by both: no gain
    CHECK(!wantsTrip(100, noGain, 3));

    // wantsTrip(): east of the map, portal 10 from the hub (1347 tiles of walk), 8 places gaining ~1170 each
    const Goal east10[] = {{1856, 682}, {1799, 625}, {1652, 451}, {1834, 637}, {1906, 709}, {1916, 742}, {1979, 743}, {2063, 889}};
    CHECK(wantsTrip(1347, east10, 8));
    // portal 11 from portal 9 (2797 tiles), 30 places gaining ~2000
    Goal east11[30];
    for (auto& g : east11) { g = {2600, 400}; }
    CHECK(wantsTrip(2797, east11, 30));
    CHECK(!wantsTrip(3600, east11, 30));            // too far to walk
    CHECK(!wantsTrip(1347, east10, 2));             // only two places
    const Goal small[] = {{900, 700}, {900, 700}, {900, 700}, {900, 700}};    // gain 200 < 300
    CHECK(!wantsTrip(100, small, 4));
    const Goal half[] = {{1000, 700}, {1000, 700}, {1000, 700}};              // gain 300 but 70 % of the old way
    CHECK(!wantsTrip(100, half, 3));
    const Goal three[] = {{1000, 500}, {1000, 500}, {1000, 500}};             // 3 x 500 = 1500
    CHECK(wantsTrip(700, three, 3));                // 1500 >= 2 x 700
    CHECK(!wantsTrip(800, three, 3));               // 1500 < 2 x 800
    CHECK(!wantsTrip(0, three, 3));
    CHECK(!wantsTrip(100, nullptr, 3));
    // tally(): what the log reports
    CHECK(tally(three, 3).count == 3);
    CHECK(tally(three, 3).saved == 1500.0);
    CHECK(tally(half, 3).count == 0);               // 300 gained but 70 % of the old way
    CHECK(tally(small, 4).count == 0 && tally(small, 4).saved == 0.0);
    CHECK(tally(nullptr, 3).count == 0);
    CHECK(tally(three, 0).count == 0);
    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("portal_join_test: all passed\n");
    return EXIT_SUCCESS;
}

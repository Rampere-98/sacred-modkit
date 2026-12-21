// Characterization tests for ZoneRules (src/game/zone_rules.h), the thresholds of AutoAttack::judgeZone.
// Build: g++ -std=c++20 -Isrc/game tests/zone_rules_test.cpp -o zone_rules_test && ./zone_rules_test
// Cases come from the notes in judgeZone: A5 level 15 in a 6-10 region (2026-11-14), the level 11 Dwarf in a 1-4
// region (2026-11-12), the Daemon level 13 from region 2 (levels 4-7) back to region 1.
#include "zone_rules.h"

#include <cstdio>
#include <cstdlib>

using namespace ZoneRules;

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

int main()
{
    // outgrown: side quests only, exactly 5 levels below counts.
    CHECK(outgrown(false, 10, 15));  // A5 level 15, region 6-10: left out
    CHECK(!outgrown(false, 10, 14)); // 4 levels below: still counts
    CHECK(!outgrown(true, 10, 40));  // a main quest never is outgrown
    CHECK(outgrown(false, 4, 9));
    CHECK(!outgrown(false, 20, 15)); // region above the hero

    // enemiesFit: the window is [hero - 4, hero + 5] over the region's range.
    CHECK(!enemiesFit(1, 4, 11));  // the Dwarf: hi 4 + 4 = 8 < 11
    CHECK(enemiesFit(1, 7, 11));   // hi 7 + 4 = 11 >= 11
    CHECK(enemiesFit(16, 20, 11)); // lo 16 <= 11 + 5
    CHECK(!enemiesFit(17, 20, 11)); // lo 17 > 16: too hard
    CHECK(enemiesFit(5, 9, 9));

    // worthStaying: a quest, a chest, or 3 enemies; two enemies are not enough.
    CHECK(!worthStaying(0, 0, 0));
    CHECK(!worthStaying(0, 2, 0));
    CHECK(worthStaying(0, 3, 0));
    CHECK(worthStaying(1, 0, 0));
    CHECK(worthStaying(0, 0, 1));

    // chestsCounted: a chest in a region 5+ levels below the hero does not keep the zone "worth staying".
    CHECK(chestsCounted(1, 18, 41) == 0); // A4 18-12: region 8-18, hero 41
    CHECK(chestsCounted(1, 30, 36) == 0); // A5 18-12: region 12 (10-30), hero 36
    CHECK(chestsCounted(1, 30, 35) == 0); // boundary: 30 + 5 = 35 <= 35
    CHECK(chestsCounted(1, 30, 34) == 1); // 4 levels below: still counts
    CHECK(chestsCounted(0, 30, 34) == 0);
    CHECK(chestsCounted(1, 40, 36) == 1); // region above the hero
    CHECK(!worthStaying(0, 0, chestsCounted(1, 18, 41)));
    CHECK(worthStaying(1, 0, chestsCounted(1, 18, 41)));  // a quest goal still keeps it
    CHECK(worthStaying(0, 3, chestsCounted(1, 18, 41)));  // fitting enemies still keep it

    // signRegionTooLow: the Daemon, level 13, region 2 (levels 4-7): 7 + 5 = 12 <= 13 -> not back.
    CHECK(signRegionTooLow(7, 13));
    CHECK(signRegionTooLow(8, 13));  // boundary: 8 + 5 = 13 <= 13
    CHECK(!signRegionTooLow(9, 13)); // 9 + 5 = 14 > 13

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("zone_rules_test: all checks passed\n");
    return EXIT_SUCCESS;
}

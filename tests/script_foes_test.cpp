// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/script_foes_test.cpp -o t && ./t
#include "script_foes.h"

#include <cstdio>
#include <cstdlib>

using namespace ScriptFoes;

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
    const std::vector<Spot> spots = {{10261, 4127, 674, "pos_FrauSpawn_10261"},
                                     {10261, 4117, 665, "pos_GuardSpawn_1_10261"},
                                     {10261, 4121, 661, "pos_GuardSpawn_2_10261"},
                                     {1202, 2477, 2170, "pos_geh_hin1202"},
                                     {1103, 4043, 329, "pos_Priester1"}};
    CHECK(isFoeSpotName("pos_GuardSpawn_1_10261") && isFoeSpotName("pos_gegner1_2503") && isFoeSpotName("pos_boss1113"));
    CHECK(isFoeSpotName("pos_Priester1") && isFoeSpotName("pos_schergengo") && isFoeSpotName("pos_soldaten1402a"));
    CHECK(!isFoeSpotName("pos_FrauSpawn_10261") && !isFoeSpotName("pos_ziel1113") && !isFoeSpotName("pos_geh_hin1202"));
    CHECK(containsNoCase("pos_BOSS1_1111", "boss") && !containsNoCase("pos_gegner1", "boss"));
    // 10261: the hero at 4112,658 is 8.6 tiles from guard spot 1 (idx 1) and 9.5 from spot 2 (idx 2): the nearer.
    CHECK(seekSpot(10261, 4112, 658, spots) == 1);
    // Far away it is not in fight mode.
    CHECK(seekSpot(10261, 3185, 1954, spots) == -1);
    // The journal's centre 4084,659 is 33.5 tiles from guard spot 1: within the 45, and outside the 30 it used to be.
    CHECK(seekSpot(10261, 4084, 659, spots) == 1);
    CHECK(seekSpot(10261, 4084, 659, spots, 30.0) == -1);
    // At 4112,640: 25.5 tiles from spot 1 and 22.8 from spot 2 (idx 2): within the seek radius, and not within 20.
    CHECK(seekSpot(10261, 4112, 640, spots) == 2);
    CHECK(seekSpot(10261, 4112, 640, spots, 20.0) == -1);
    // A quest whose spots are not foes (1202: a walk-to spot) never switches the seek on; nor another quest's foes.
    CHECK(seekSpot(1202, 2477, 2170, spots) == -1);
    CHECK(seekSpot(1103, 4112, 658, spots) == -1);
    CHECK(seekSpot(1103, 4040, 330, spots) == 4);       // 3.2 tiles from the priest's spot
    // The foe at a guard spot is picked: 4120,662 is 4.2 tiles from spot 1 and 8.9 from the hero (4118,666: 10.0).
    const std::vector<std::pair<int, int>> foes = {{4120, 662}, {4140, 640}, {4118, 666}};
    CHECK(pickFoe(10261, spots, foes, 4112, 658) == 0);
    // 4140,640 is 34.0 tiles from spot 1 and 28.3 from spot 2: no foe of the quest's.
    const std::vector<std::pair<int, int>> distant = {{4140, 640}};
    CHECK(pickFoe(10261, spots, distant, 4112, 658) == -1);
    CHECK(pickFoe(1202, spots, foes, 2477, 2170) == -1);
    // The 20 tile limit: 4139,665 is 22.0 from spot 1 and 18.4 from spot 2 (in); 4142,665 is 25.0 and 21.4 (out).
    const std::vector<std::pair<int, int>> edgeIn = {{4139, 665}};
    const std::vector<std::pair<int, int>> edgeOut = {{4142, 665}};
    CHECK(pickFoe(10261, spots, edgeIn, 4112, 658) == 0);
    CHECK(pickFoe(10261, spots, edgeOut, 4112, 658) == -1);
    const std::vector<std::pair<int, int>> none;
    CHECK(pickFoe(10261, spots, none, 4112, 658) == -1);
    if (g_failed)
    {
        std::printf("script_foes_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("script_foes_test: all passed\n");
    return EXIT_SUCCESS;
}

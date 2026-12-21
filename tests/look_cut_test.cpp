// Tests for LookCut (src/game/look_cut.h).
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/look_cut_test.cpp -o look_cut_test && ./look_cut_test
#include "look_cut.h"

#include <cstdio>
#include <cstdlib>

using namespace LookCut;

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
    Goal quiet;                                          // a point goal, nothing near (15016, 10261, 31 in A4/A5)
    CHECK(indoorWaitMs(quiet) == kIndoorQuietMs);
    CHECK(outdoorLimitMs(quiet) == kOutdoorQuietMs);
    CHECK(kIndoorQuietMs == 8000 && kOutdoorQuietMs == 120000);
    Goal escort;                                         // 202: talk offsets up to 400 s
    escort.escort = true;
    CHECK(indoorWaitMs(escort) == kIndoorFullMs);
    CHECK(outdoorLimitMs(escort) == kOutdoorFullMs);
    Goal kill;
    kill.kill = true;
    CHECK(indoorWaitMs(kill) == kIndoorQuietMs);         // a kill quest waits nothing indoors
    CHECK(outdoorLimitMs(kill) == kOutdoorFullMs);       // but fights outdoors for the full time
    Goal sign;
    sign.signNear = true;
    CHECK(indoorWaitMs(sign) == kIndoorFullMs);
    CHECK(outdoorLimitMs(sign) == kOutdoorFullMs);
    Goal cr;
    cr.creatureNear = true;
    CHECK(indoorWaitMs(cr) == kIndoorFullMs);
    CHECK(outdoorLimitMs(cr) == kOutdoorFullMs);
    Goal named;
    named.creatureGoal = true;
    CHECK(indoorWaitMs(named) == kIndoorFullMs);
    CHECK(outdoorLimitMs(named) == kOutdoorFullMs);
    CHECK(kIndoorQuietMs < kIndoorFullMs && kOutdoorQuietMs < kOutdoorFullMs);
    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("look_cut_test: all passed\n");
    return EXIT_SUCCESS;
}

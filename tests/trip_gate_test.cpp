// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/trip_gate_test.cpp -o t && ./t
#include "trip_gate.h"

#include <cstdio>
#include <cstdlib>

using namespace TripGate;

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
    CHECK(longTripWaits(2, 7.0, 26, false));      // 1302 in the arena, 26 potions: the trip waits
    CHECK(!longTripWaits(0, 7.0, 26, false));     // an ordinary quest: the trip goes on as before
    CHECK(!longTripWaits(2, 400.0, 26, false));   // the quest is far: the shop on the way is fine
    CHECK(!longTripWaits(2, 7.0, 1, false));      // nearly out of potions
    CHECK(!longTripWaits(2, 7.0, 26, true));      // the pack is full right now
    CHECK(longTripWaits(2, 60.0, 26, false));                                // the edge: 60 tiles still waits
    CHECK(!longTripWaits(2, 60.01, 26, false));
    CHECK(longTripWaits(2, 7.0, 3, false));                                  // 3 potions still wait
    CHECK(!longTripWaits(2, 7.0, 2, false));
    CHECK(longTripWaits(2, 7.0, 26, false, kMaxWaitMs - 1));                 // waiting, not over yet
    CHECK(!longTripWaits(2, 7.0, 26, false, kMaxWaitMs));                    // 10 min: the trip goes
    if (g_failed)
    {
        std::printf("trip_gate_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("trip_gate_test: all passed\n");
    return EXIT_SUCCESS;
}

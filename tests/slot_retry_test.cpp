// Tests for SlotRetry (slot_retry.h). Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/slot_retry_test.cpp -o t && ./t
#include "slot_retry.h"

#include <cstdio>
#include <cstdlib>

using namespace SlotRetry;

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
    CHECK(delayMs(1) == 10000 && delayMs(2) == 30000 && delayMs(3) == 120000);
    CHECK(delayMs(4) == 300000 && delayMs(50) == 300000);
    CHECK(delayMs(0) == 10000);                 // never a zero wait
    CHECK(due(5, 0));                           // never set: due
    CHECK(!due(1000, 2000) && due(2000, 2000) && due(2001, 2000));
    CHECK(due(10, 0xFFFFFFF0u + 20u));          // until = 4 (mod 2^32) is in the past for now = 10
    CHECK(due(10, 4u));
    CHECK(!due(0xFFFFFFF0u, 4u));               // until just past the wrap, now just before it
    CHECK(!due(0xFFFFFFF0u, 5u));               // until just past the wrap, now just before it: not due
    // The A5 episode: 429 tries in 15.5 min become at most 1 + 1 + 1 + 1 + 3 = 7 with this schedule.
    {
        uint32_t t = 0, until = 0;
        int tries = 0, fails = 0;
        for (; t < 15 * 60000u + 30000u; t += 2000)
        {
            if (!due(t, until))
            {
                continue;
            }
            ++tries;
            until = t + delayMs(++fails);
        }
        CHECK(tries >= 5 && tries <= 9);
    }
    if (g_failed)
    {
        std::printf("slot_retry_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("slot_retry_test: all passed\n");
    return EXIT_SUCCESS;
}

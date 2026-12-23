// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/order_clock_test.cpp -o t && ./t
#include "order_clock.h"

#include <cstdio>

using namespace OrderClock;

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
    // A5, 22-12, quest 15021: an earlier visit stalled 113 tiles off; the next sets out 2582 tiles off and walks
    // 33 min to 586 tiles. The way is no stall.
    {
        Stall s;
        reset(s, 300.0);
        uint32_t stalled = 0;
        for (int i = 0; i < 600; ++i)            // 10 min standing 113 tiles off, a tick a second (the first is the way there)
        {
            stalled = tick(s, 1000, 113.0);
        }
        CHECK(stalled == 599000);
        stalled = tick(s, 3600000, 2582.0);      // back an hour later, from far off
        CHECK(stalled == 600000);                // what stalled before is kept, and the second of way there, now lost
        double d = 2582.0;
        for (int i = 0; i < 1996; ++i)           // a tile a second, down to 586
        {
            d -= 1.0;
            stalled = tick(s, 1000, d);
        }
        CHECK(d == 586.0);
        CHECK(stalled < 600000 + 15000);         // never more than the last ten tiles' seconds on top
        for (int i = 0; i < 590; ++i)            // then it stands there: that counts, on top of the 10 min
        {
            stalled = tick(s, 1000, 586.0);
        }
        CHECK(stalled > 1180000 && stalled <= 1200000);
        stalled = tick(s, 20000, 586.0);
        CHECK(stalled > 1200000);                // the 20 min reached
    }
    // At the goal's place no time counts.
    {
        Stall s;
        reset(s, 40.0);
        uint32_t stalled = 0;
        for (int i = 0; i < 3000; ++i)
        {
            stalled = tick(s, 1000, 12.0);
        }
        CHECK(stalled == 0);
    }
    // A gap of 30 s or more is not time gone for the goal.
    {
        Stall s;
        reset(s, 200.0);
        CHECK(tick(s, 29000, 200.0) == 29000);
        CHECK(tick(s, 30000, 200.0) == 29000);
    }
    // Going to and fro between two goals with nothing gained still adds up (A5, the night of 17-11).
    {
        Stall s;
        reset(s, 200.0);
        uint32_t stalled = 0;
        for (int visit = 0; visit < 5; ++visit)
        {
            stalled = tick(s, 600000, 200.0);    // back from the other goal
            for (int i = 0; i < 300; ++i)        // 5 min here, no nearer
            {
                stalled = tick(s, 1000, 200.0);
            }
        }
        CHECK(stalled == 1500000);
    }
    // Getting 100 tiles nearer and being thrown back to where it began, over and over (review 23-12, 1): the way of
    // a visit that is lost counts, so the 20 min are reached.
    {
        Stall s;
        reset(s, 500.0);
        uint32_t stalled = 0;
        uint32_t afterFirst = 0;
        for (int visit = 0; visit < 5; ++visit)
        {
            stalled = tick(s, 40000, 500.0);     // back at the start after 40 s away
            for (int i = 1; i <= 600; ++i)       // 10 min getting 100 tiles nearer
            {
                stalled = tick(s, 1000, 500.0 - i / 6.0);
            }
            if (visit == 0)
            {
                afterFirst = stalled;
            }
        }
        CHECK(afterFirst < 120000);              // the first way is no stall
        CHECK(stalled > 1200000);
    }
    // A way taken up again where it was left (a fight on the way, 40 s) is still the way.
    {
        Stall s;
        reset(s, 1000.0);
        uint32_t stalled = 0;
        double d = 1000.0;
        for (int leg = 0; leg < 8; ++leg)
        {
            stalled = tick(s, 40000, d);
            for (int i = 0; i < 100; ++i)
            {
                d -= 1.0;
                stalled = tick(s, 1000, d);
            }
        }
        CHECK(d == 200.0);
        CHECK(stalled < 120000);
    }
    // A long way with a few tiles lost in a fight (review 23-12 of d5bfb6b3): only that share of the way counts.
    {
        Stall s;
        reset(s, 2500.0);
        uint32_t stalled = 0;
        double d = 2500.0;
        for (int i = 0; i < 2000; ++i)           // 33 min, 2000 tiles nearer
        {
            d -= 1.0;
            stalled = tick(s, 1000, d);
        }
        stalled = tick(s, 40000, 515.0);         // a fight of 40 s leaves it 15 tiles farther off
        CHECK(stalled < 40000);
    }
    // Dead after 2400 tiles of way and back in the world 800 off: a third of the way was lost.
    {
        Stall s;
        reset(s, 2500.0);
        uint32_t stalled = 0;
        double d = 2500.0;
        for (int i = 0; i < 2400; ++i)
        {
            d -= 1.0;
            stalled = tick(s, 1000, d);
        }
        stalled = tick(s, 60000, 900.0);
        CHECK(stalled > 780000 && stalled < 830000);
    }
    // A jump that leaves the hero farther off within a tick (a portal, stairs) begins another visit (review 23-12, 2):
    // the way back is no stall.
    {
        Stall s;
        reset(s, 100.0);
        uint32_t stalled = 0;
        for (int i = 0; i < 5; ++i)
        {
            stalled = tick(s, 1000, 100.0);
        }
        CHECK(stalled == 5000);
        stalled = tick(s, 1000, 900.0);
        CHECK(stalled == 5000);
        double d = 900.0;
        for (int i = 0; i < 780; ++i)            // back down to 120, a tile a second
        {
            d -= 1.0;
            stalled = tick(s, 1000, d);
        }
        CHECK(stalled < 20000);
    }

    if (g_failed)
    {
        std::printf("order_clock_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("order_clock_test: all passed\n");
    return 0;
}

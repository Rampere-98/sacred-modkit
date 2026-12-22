// Tests for GiverClock (src/game/giver_clock.h): the 20 min a giver is followed restart with progress; 60 min in all.
// Build: g++ -std=c++20 -Isrc/game tests/giver_clock_test.cpp -o giver_clock_test && ./giver_clock_test
// Cases from docs/Revision-2026-12-16.md («prueba 22-12», point 1): A5 left four givers at 20 min that were 2500+ tiles off.
#include "giver_clock.h"

#include <cstdio>

using namespace GiverClock;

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

static constexpr uint32_t S = 1000;
static constexpr uint32_t MIN = 60000;

int main()
{
    // 1. A giver 2600 tiles off, 100 tiles/min, a pass every 30 s: never left on its way (26 min, over the old 20).
    {
        State s;
        bool left = false;
        double off = 2600.0;
        for (int i = 0; i < 52; ++i)
        {
            left = left || step(s, off, 30 * S);
            off -= 50.0;
        }
        CHECK(!left);
        CHECK(s.totalMs == 52u * 30 * S);
        CHECK(s.totalMs > 20 * MIN);
    }
    // 2. No progress at all: left at 20 min. The first pass sets the first look (clock at 0); 40 more of 30 s are
    //    20 min exactly (not over), the next is.
    {
        State s;
        CHECK(!step(s, 2600.0, 30 * S));
        for (int i = 0; i < 40; ++i)
        {
            CHECK(!step(s, 2600.0, 30 * S));
        }
        CHECK(s.spentMs == 20 * MIN);
        CHECK(step(s, 2600.0, 30 * S));
    }
    // 3. 2 tiles/min: 40 tiles of progress take 21 min, so the 20 min never run out; the 60 min in all do.
    {
        State s;
        double off = 2600.0;
        int leftAt = 0;
        for (int i = 1; i <= 80 && !leftAt; ++i)
        {
            if (step(s, off, MIN))
            {
                leftAt = i;
            }
            off -= 2.0;
        }
        CHECK(leftAt == 61);        // 61 min: 3 660 000 ms over 3 600 000
    }
    // 4. A way that turns back does not restart the clock: `best` only goes down.
    {
        State s;
        step(s, 100.0, 30 * S);
        CHECK(s.best == 100.0);
        step(s, 500.0, 30 * S);
        CHECK(s.best == 100.0);
        CHECK(s.spentMs == 30 * S);
        step(s, 70.0, 30 * S);          // 30 tiles nearer than best: not yet progress
        CHECK(s.best == 100.0);
        CHECK(s.spentMs == 60 * S);
        step(s, 59.0, 30 * S);          // 41 tiles nearer: progress
        CHECK(s.best == 59.0);
        CHECK(s.spentMs == 0);
    }
    // 5. A new State (the entry erased) starts from nothing.
    {
        State s;
        for (int i = 0; i < 50; ++i)
        {
            step(s, 300.0, 30 * S);
        }
        CHECK(over(s));
        s = State{};
        CHECK(!over(s));
        CHECK(s.totalMs == 0 && s.spentMs == 0);
        CHECK(!step(s, 300.0, 30 * S));
    }
    // 6. `over` follows the limits given.
    {
        State s;
        s.spentMs = 11 * MIN;
        CHECK(!over(s));
        CHECK(over(s, 10 * MIN));
        s.spentMs = 0;
        s.totalMs = 61 * MIN;
        CHECK(over(s));
    }
    if (g_failed == 0)
    {
        std::printf("giver_clock_test: all passed\n");
    }
    return g_failed == 0 ? 0 : 1;
}

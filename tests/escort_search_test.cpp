// Tests for EscortSearch (escort_search.h). Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/escort_search_test.cpp -o t && ./t
#include "escort_search.h"

#include <cstdio>
#include <cstdlib>

using namespace EscortSearch;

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

// Steps of 1 s from `from` for `ms`; true if GiveUp came.
static bool run(State& s, uint32_t from, uint32_t ms, bool nearPlace)
{
    for (uint32_t t = 0; t <= ms; t += 1000)
    {
        if (step(s, from + t, nearPlace) == Verdict::GiveUp)
        {
            return true;
        }
    }
    return false;
}

int main()
{
    // The first step only sets the clock.
    {
        State s;
        CHECK(step(s, 100000, false) == Verdict::Keep && s.activeMs == 0);
    }
    // Far from every place: 20 min do not end the search (the 06:04->06:19 visit of A5, 1516 tiles off).
    {
        State s;
        CHECK(!run(s, 1000, 20 * 60000u, false));
        CHECK(s.activeMs >= 19 * 60000u && s.nearMs == 0);
    }
    // At the place, no sign of him: given up after 3 min there (the 05:08->05:34 visit, 16 tiles off).
    {
        State s;
        CHECK(!run(s, 1000, 170000, true));
        CHECK(run(s, 172000, 20000, true));
    }
    // Near for 2 min, away, near again for 2 min: the near time adds up to 3 min.
    {
        State s;
        CHECK(!run(s, 1000, 120000, true));
        CHECK(!run(s, 122000, 600000, false));
        CHECK(run(s, 723000, 70000, true));
    }
    // 30 min walking for him whatever the place: given up.
    {
        State s;
        CHECK(run(s, 1000, 31 * 60000u, false));
    }
    // A gap longer than 5 s (another goal's time, a shop) is not counted; the 12:06->12:43 visit's 37 min of other work.
    {
        State s;
        step(s, 1000, false);
        step(s, 3000, false);
        CHECK(s.activeMs == 2000);
        CHECK(step(s, 3000 + 37 * 60000u, true) == Verdict::Keep);
        CHECK(s.activeMs == 2000 && s.nearMs == 0);
    }
    // After a give-up the state is clean; found() also resets it.
    {
        State s;
        CHECK(run(s, 1000, 200000, true));
        CHECK(s.activeMs == 0 && s.nearMs == 0 && s.lastTick == 0);
        step(s, 5000, true);
        step(s, 6000, true);
        found(s);
        CHECK(s.activeMs == 0 && s.lastTick == 0);
    }
    // Tick-count wrap between two steps: unsigned difference, counted as 1 s.
    {
        State s;
        step(s, 0xFFFFFFFFu - 500u, true);
        step(s, 500u, true);
        CHECK(s.activeMs == 1001u);
    }
    // Steps 6 s apart never count as active time, but 3 h of wall clock end the search (review E1).
    {
        State s;
        bool gave = false;
        for (uint32_t t = 1000; t < 3u * 3600u * 1000u + 20000u && !gave; t += 6000)
        {
            gave = step(s, t, false) == Verdict::GiveUp;
        }
        CHECK(gave);
        CHECK(s.activeMs == 0 && s.firstTick == 0);
    }
    if (g_failed)
    {
        std::printf("escort_search_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("escort_search_test: all passed\n");
    return EXIT_SUCCESS;
}

// Tests for GoalHold (src/game/goal_hold.h): keep a goal blocked for a short while instead of turning to a far one.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/goal_hold_test.cpp -o goal_hold_test && ./goal_hold_test
// Cases from docs/propuestas/vaiven-metas.md (A4/A5, 2026-12-16: 3 min blocks, B at 1200-1600 tiles).
#include "goal_hold.h"

#include <cstdint>
#include <cstdio>

using namespace GoalHold;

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

static In mk(int64_t left, double way)
{
    In in;
    in.blockedLeftMs = left;
    in.newWayTiles = way;
    return in;
}

int main()
{
    const int64_t m3 = 3 * 60000, m5 = 5 * 60000, m10 = 10 * 60000;
    CHECK(hold(mk(m3, 1500)));  // the A4 case: 3 min block, B at 1500 tiles (14 min)
    CHECK(!hold(mk(0, 1500)));  // not blocked: nothing to hold
    CHECK(!hold(mk(-1, 1500)));
    CHECK(!hold(mk(m10, 1500))); // 10 min block: no longer temporary
    CHECK(hold(mk(m5, 1500)));   // the limit is inclusive
    CHECK(!hold(mk(m5 + 1, 1500)));
    CHECK(!hold(mk(m3, 100)));  // B at 55 s: reachable within the block, turn to it
    CHECK(hold(mk(m3, 330)));   // 3 min 3 s away at 1.8 tiles/s: hold (324 is the exact edge, avoided: float)
    CHECK(!hold(mk(m3, 320)));  // 2 min 58 s away: turn to it
    CHECK(hold(mk(m3, -1.0)));  // unknown way: hold
    CHECK(etaMs(180.0) == 100000);
    {
        In in = mk(m3, 1500);
        in.newForced = true;
        CHECK(!hold(in)); // ForceQuest goes first
    }
    {
        In in = mk(m3, 1500);
        in.newTier = 1;
        CHECK(!hold(in)); // before it is lost
    }
    {
        In in = mk(m3, 1500);
        in.newTier = 2;
        CHECK(!hold(in)); // a deadline running
    }
    {
        In in = mk(m3, 1500);
        in.newTier = 0;
        CHECK(hold(in));
    }
    {
        In in = mk(m3, 1500);
        in.newTier = -1;
        CHECK(hold(in)); // the quests for last do not rush
    }
    {
        In in = mk(m3, 1500);
        in.holdsInRow = 1;
        CHECK(hold(in));
    }
    {
        In in = mk(m3, 1500);
        in.holdsInRow = 2;
        CHECK(!hold(in)); // held twice: the order turns
    }

    // G1: a block not counted yet, also with a high tick count (the signed difference alone failed there).
    CHECK(countsNewBlock(0, 0x90000000u));               // none counted, high tick count: counts
    CHECK(countsNewBlock(100000, 106000));               // 6 s later: counts
    CHECK(!countsNewBlock(100000, 105000));              // 5 s: not yet
    CHECK(countsNewBlock(0xFFFFFF00u, 0x00002000u));     // across the wrap

    if (g_failed)
    {
        std::printf("goal_hold_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("goal_hold_test: all passed\n");
    return 0;
}

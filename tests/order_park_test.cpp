// Tests for OrderPark (src/game/order_park.h), the pure core of the order's staged parking of skipped quests.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/order_park_test.cpp -o order_park_test && ./order_park_test
// The 15058 numbers come from docs/Atascos-2026-12-16.md §3 (A5, 63 h: 37 «gone for long» skips every 30 min).
#include "dead_goal.h"
#include "order_park.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

using namespace OrderPark;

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

static constexpr uint32_t MIN = 60000u;
static constexpr uint32_t H = 3600000u;

int main()
{
    // 1. A fresh state is not parked.
    {
        State s;
        CHECK(!parked(s, 0));
        CHECK(!parked(s, 123456));
        CHECK(leftMs(s, 5) == 0);
    }
    // 2. The first skip parks 30 min, to the millisecond.
    {
        State s;
        onSkip(s, 1000);
        CHECK(s.fruitless == 1);
        CHECK(s.until == 1000 + 30 * MIN);
        CHECK(parked(s, 1000 + 30 * MIN - 1));
        CHECK(!parked(s, 1000 + 30 * MIN));
    }
    // 3. The steps: 30 min, 2 h, 6 h, 24 h, then 24 h again.
    {
        State s;
        const uint32_t want[] = {30 * MIN, 2 * H, 6 * H, 24 * H, 24 * H, 24 * H};
        uint32_t now = 0;
        for (int i = 0; i < 6; ++i)
        {
            onSkip(s, now);
            CHECK(s.until == now + want[i]);
            CHECK(parkMs(s.fruitless) == want[i]);
            now = s.until;   // it comes back when the park ends, is skipped again
        }
        CHECK(s.fruitless == 6);
    }
    // 4. 15058 on A5 (63 h): six skips instead of the 126 of a fixed 30 min (skips at 0, 0.5, 2.5, 8.5, 32.5, 56.5 h).
    {
        State s;
        uint32_t now = 0;
        int skips = 0;
        while (now < 63 * H)
        {
            onSkip(s, now);
            ++skips;
            now = s.until;
        }
        CHECK(skips == 6);
    }
    // 5. A real step of the quest starts over: not parked, and the next skip is the 30 min again.
    {
        State s;
        onSkip(s, 0);
        onSkip(s, 31 * MIN);
        onSkip(s, 3 * H);
        CHECK(s.fruitless == 3);
        onStep(s);
        CHECK(s.fruitless == 0 && s.until == 0);
        CHECK(!parked(s, 3 * H + 1));
        onSkip(s, 4 * H);
        CHECK(s.fruitless == 1 && s.until == 4 * H + 30 * MIN);
    }
    // 6. Nothing but a step touches the count: a state left alone (a level or journal change gives it no call) keeps
    //    both its park and its skips in a row.
    {
        State s;
        onSkip(s, 0);
        onSkip(s, 31 * MIN);
        const State before = s;
        CHECK(parked(s, 60 * MIN));
        CHECK(s.until == before.until && s.fruitless == before.fruitless);
        CHECK(parked(s, 31 * MIN + 2 * H - 1));
    }
    // 7. Quests do not share state: each its own.
    {
        State a, b;
        onSkip(a, 0);
        onSkip(a, 40 * MIN);
        onSkip(b, 0);
        CHECK(a.fruitless == 2 && b.fruitless == 1);
        onStep(a);
        CHECK(b.fruitless == 1 && parked(b, 10 * MIN));
    }
    // 8. `until` never ends as 0 (0 means not parked): a wrap onto 0 becomes 1.
    {
        State s;
        const uint32_t now = 0xFFFFFFFFu - 30 * MIN + 1u;   // now + 30 min wraps to exactly 0
        onSkip(s, now);
        CHECK(s.until == 1);
        CHECK(parked(s, now));
    }
    // 9. A park across the tick count's wrap still holds, and ends on time.
    {
        State s;
        const uint32_t now = 0xFFFFFFFFu - 10 * MIN;
        onSkip(s, now);                                      // until = now + 30 min, wrapped
        CHECK(s.until < now);
        CHECK(parked(s, now + 29 * MIN));
        CHECK(!parked(s, now + 30 * MIN));
    }
    // 10. The count stops at its cap: no overflow, the park stays 24 h.
    {
        State s;
        for (int i = 0; i < 5000; ++i)
        {
            onSkip(s, 0);
        }
        CHECK(s.fruitless == kMaxFruitless);
        CHECK(s.until == 24 * H);
    }
    // 11. Kept beside the exe: the ms left round-trips, and a run with nothing left starts not parked.
    {
        State s;
        onSkip(s, 5000);
        const uint32_t left = leftMs(s, 5000 + 10 * MIN);
        CHECK(left == 20 * MIN);
        const uint32_t restarted = 777;                      // the next run's tick count
        State t;
        t.until = untilFromLeft(left, restarted);
        CHECK(t.until == restarted + 20 * MIN);
        CHECK(parked(t, restarted + 20 * MIN - 1) && !parked(t, restarted + 20 * MIN));
        CHECK(untilFromLeft(0, restarted) == 0);
        CHECK(leftMs(s, 5000 + 30 * MIN) == 0);              // over: nothing is kept
        CHECK(untilFromLeft(0xFFFFFFFFu - 100u, 101u) == 1); // the sum wraps onto 0
    }

    // 12. keepLonger: a park still running that outlasts the proposed one is kept; an over, equal or shorter one is not.
    {
        const uint32_t now = 10000;
        CHECK(keepLonger(now + 6 * H, now + 2 * H, now));
        CHECK(!keepLonger(now + 2 * H, now + 2 * H, now));      // equal: nothing to keep
        CHECK(!keepLonger(now + 1 * H, now + 2 * H, now));
        CHECK(!keepLonger(0, now + 2 * H, now));                // none
        CHECK(!keepLonger(now - 1, now - 100, now));            // over already
        // across the wrap
        const uint32_t w = 0xFFFFF000u;
        CHECK(keepLonger(w + 6 * H, w + 2 * H, w));
        CHECK(!keepLonger(w + 2 * H, w + 6 * H, w));
    }
    // 13. The 45 min cap with OrderPark and deadGoal (review 59b680dc P1, P2).
    {
        const uint32_t now = 50000;
        // 13a. Nothing longer there: the cap's 2 h and «3 other quests done».
        {
            uint32_t until = now + 30 * MIN;   // the first skip's 30 min
            int untilDone = 0;
            CHECK(capPark(until, untilDone, now, 7));
            CHECK(until == now + 2 * H && untilDone == 10);
        }
        // 13b. Parked 2 h exactly (the second skip): the cap still applies, with its untilDone, as before.
        {
            uint32_t until = now + 2 * H;
            int untilDone = 0;
            CHECK(capPark(until, untilDone, now, 7));
            CHECK(until == now + 2 * H && untilDone == 10);
        }
        // 13c. Parked 6 h and 24 h (OrderPark's third and later skips): the cap does not shorten it nor set untilDone.
        {
            State s;
            for (int i = 0; i < 3; ++i)
            {
                onSkip(s, now);
            }
            CHECK(s.until == now + 6 * H);
            uint32_t until = s.until;
            int untilDone = 0;
            CHECK(!capPark(until, untilDone, now, 7));
            CHECK(until == now + 6 * H && untilDone == 0);
            onSkip(s, now);
            until = s.until;
            CHECK(!capPark(until, untilDone, now, 7));
            CHECK(until == now + 24 * H);
        }
        // 13d. Not parked at all, and a park over: the cap applies.
        {
            uint32_t until = 0;
            int untilDone = 0;
            CHECK(capPark(until, untilDone, now, 0));
            CHECK(until == now + 2 * H && untilDone == 3);
            until = now - 5;
            untilDone = 0;
            CHECK(capPark(until, untilDone, now, 0));
            CHECK(until == now + 2 * H);
        }
        // 13e. The sum wrapping onto 0 is stored as 1.
        {
            uint32_t until = 0;
            int untilDone = 0;
            CHECK(capPark(until, untilDone, 0u - 2 * H, 0));
            CHECK(until == 1u);
        }
        // 13f. deadGoal on a quest parked 24 h: its 1 h does not shorten it (the caller's keepLonger); with no long
        //      park its own hours stand.
        {
            State s;
            for (int i = 0; i < 4; ++i)
            {
                onSkip(s, now);
            }
            DeadGoal::State st{s.until, 0, 1};      // one dead goal so far: the next is the second, 1 h
            const DeadGoal::Result r = DeadGoal::decide(15058, now, std::nullopt, st);
            CHECK(r.kind == DeadGoal::Kind::Penalized && r.hours == 1);
            CHECK(st.until == now + H);
            CHECK(keepLonger(s.until, st.until, now));
            State none;
            DeadGoal::State st2{0, 0, 1};
            DeadGoal::decide(15058, now, std::nullopt, st2);
            CHECK(!keepLonger(none.until, st2.until, now) && st2.until == now + H);
        }
    }

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("order_park_test: all passed\n");
    return EXIT_SUCCESS;
}

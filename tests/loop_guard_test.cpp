// Tests for LoopGuard (src/game/loop_guard.h): the bar on a way out bounced through and on a goal's ways in.
// Build: g++ -std=c++20 -Isrc/game tests/loop_guard_test.cpp -o loop_guard_test && ./loop_guard_test
// Cases from docs/Atascos-2026-12-16.md (A5: portal 5851,3113 <-> 6103,3075; house at 2433,3335, four ways in).
#include "loop_guard.h"

#include <cstdio>

using namespace LoopGuard;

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
static constexpr uint64_t A = (5851ull << 32) | 3113, B = (6103ull << 32) | 3075, C = (100ull << 32) | 200;

int main()
{
    // 1. Nothing used: nothing barred.
    {
        std::vector<Use> u;
        CHECK(!wayOutBarred(u, A, 1000));
    }
    // 2. One or two uses are a player's normal coming and going.
    {
        std::vector<Use> u;
        note(u, A, 10 * S);
        CHECK(!wayOutBarred(u, A, 11 * S));
        note(u, B, 14 * S);
        note(u, A, 18 * S);
        CHECK(!wayOutBarred(u, A, 19 * S));
        CHECK(!wayOutBarred(u, B, 19 * S));
    }
    // 3. The bounce A,B,A,B,A (every 3.8 s on A5): A barred after its third use, B not yet; after B's third, both.
    {
        std::vector<Use> u;
        uint32_t t = 100 * S;
        note(u, A, t);
        note(u, B, t += 3800);
        note(u, A, t += 3800);
        note(u, B, t += 3800);
        note(u, A, t += 3800);
        CHECK(wayOutBarred(u, A, t + 1));
        CHECK(!wayOutBarred(u, B, t + 1));
        note(u, B, t += 3800);
        CHECK(wayOutBarred(u, B, t + 1));
        // Another way out is free.
        CHECK(!wayOutBarred(u, C, t + 1));
        // The bar lasts 30 min from the last use of the three, then lifts.
        CHECK(wayOutBarred(u, A, t + 29 * MIN));
        CHECK(!wayOutBarred(u, A, t + 31 * MIN));
    }
    // 4. Three uses spread over more than 10 min are not a bounce.
    {
        std::vector<Use> u;
        note(u, A, 0);
        note(u, A, 6 * MIN);
        note(u, A, 12 * MIN);
        CHECK(!wayOutBarred(u, A, 12 * MIN + 1));
        // A fourth within 10 min of the second makes three in the window.
        note(u, A, 15 * MIN);
        CHECK(wayOutBarred(u, A, 15 * MIN + 1));
    }
    // 5. The tick count's wrap: differences are unsigned.
    {
        std::vector<Use> u;
        const uint32_t t = 0xFFFFFFFFu - 5 * S;
        note(u, A, t);
        note(u, A, t + 4 * S);
        note(u, A, t + 8 * S);     // wrapped
        CHECK(wayOutBarred(u, A, t + 9 * S));
    }
    // 6. A goal's ways in: eleven walks are still a search, the twelfth in 30 min bars it for an hour.
    {
        std::vector<Use> u;
        const uint64_t goal = (2433ull << 32) | 3335;
        uint32_t t = 0;
        for (int i = 0; i < 11; ++i)
        {
            note(u, goal, t += 2 * MIN);
        }
        CHECK(!entrancesBarred(u, goal, t + 1));
        note(u, goal, t += 2 * MIN);
        CHECK(entrancesBarred(u, goal, t + 1));
        CHECK(entrancesBarred(u, goal, t + 59 * MIN));
        CHECK(!entrancesBarred(u, goal, t + 61 * MIN));
        // Another goal is not touched.
        CHECK(!entrancesBarred(u, goal + 1, t + 1));
    }
    // 7. Twelve walks over more than 30 min (one every 5 min): not barred.
    {
        std::vector<Use> u;
        const uint64_t goal = 77;
        uint32_t t = 0;
        for (int i = 0; i < 12; ++i)
        {
            note(u, goal, t += 5 * MIN);
        }
        CHECK(!entrancesBarred(u, goal, t + 1));
    }
    // 8. The list is capped, the oldest dropped; a non-positive count never bars.
    {
        std::vector<Use> u;
        for (uint32_t i = 0; i < 100; ++i)
        {
            note(u, i, i, 16);
        }
        CHECK(u.size() == 16);
        CHECK(u.front().key == 84);
        CHECK(!barred(u, 99, 100, 0, 1000, 1000));
    }
    // 9. A town's doors in turn near one goal: eleven in 30 min are a search, the twelfth bars them for an hour.
    {
        std::vector<Use> u;
        const uint64_t goal = (300ull << 32) | 417;
        uint32_t t = 0;
        for (int i = 0; i < 11; ++i)
        {
            note(u, goal, t += 2 * MIN);
        }
        CHECK(!goalDoorsBarred(u, goal, t + 1));
        note(u, goal, t += 2 * MIN);
        CHECK(goalDoorsBarred(u, goal, t + 1));
        CHECK(goalDoorsBarred(u, goal, t + 59 * MIN));
        CHECK(!goalDoorsBarred(u, goal, t + 61 * MIN));
        CHECK(!goalDoorsBarred(u, goal + 1, t + 1));   // another goal is not touched
        // Twelve doors over more than 30 min (one every 3 min) are not a loop.
        std::vector<Use> v;
        uint32_t s = 0;
        for (int i = 0; i < 12; ++i)
        {
            note(v, goal, s += 3 * MIN);
        }
        CHECK(!goalDoorsBarred(v, goal, s + 1));
    }
    // 10. All ways barred: the oldest one is freed after a minute; some way free or too soon: nothing.
    {
        std::vector<Use> u;
        const std::vector<uint64_t> cells{A, B};
        CHECK(freeWhenAllBarred(u, cells, 1000) == -1);                  // nothing used: both free
        note(u, A, 10 * S);
        note(u, B, 12 * S);
        note(u, A, 20 * S);
        note(u, B, 22 * S);
        note(u, A, 30 * S);
        CHECK(freeWhenAllBarred(u, cells, 31 * S) == -1);                // B has 2 uses only: not barred
        note(u, B, 32 * S);
        CHECK(wayOutBarred(u, A, 33 * S) && wayOutBarred(u, B, 33 * S));
        CHECK(freeWhenAllBarred(u, cells, 33 * S) == -1);                // the oldest (A, 30 s) used 3 s ago: wait
        CHECK(freeWhenAllBarred(u, cells, 31 * S + MIN) == 0);           // A's last use 30 s, B's 32 s: A is the oldest, 61 s on
        CHECK(freeWhenAllBarred(u, cells, 32 * S + MIN) == 0);           // A 62 s since, B 60 s: A
        CHECK(freeWhenAllBarred(u, {C}, 33 * S) == -1);                  // C never used: free
        CHECK(freeWhenAllBarred(u, {}, 33 * S) == -1);                   // no ways
        // After 30 min the bars lapse by themselves: nothing to free.
        CHECK(freeWhenAllBarred(u, cells, 32 * S + 31 * MIN) == -1);
        // A freed way used again (a new use) is not freed again for a minute.
        note(u, A, 32 * S + MIN);
        CHECK(freeWhenAllBarred(u, cells, 32 * S + MIN + 10 * S) == 1);  // now B (last 32 s) is the oldest, 70 s ago
        note(u, B, 32 * S + MIN + 10 * S);
        CHECK(freeWhenAllBarred(u, cells, 32 * S + MIN + 20 * S) == -1); // both used within the minute
    }
    if (g_failed)
    {
        std::printf("loop_guard_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("loop_guard_test: all passed\n");
    return 0;
}

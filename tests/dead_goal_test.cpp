// Characterization tests for DeadGoal::decide (src/game/dead_goal.h), the pure core of AutoAttack::deadGoal.
// Build: g++ -std=c++20 -Isrc/game tests/dead_goal_test.cpp -o dead_goal_test && ./dead_goal_test
// The 1 h / 2 h / 4 h / 12 h / 24 h steps and the 10-min debounce come from docs/Estudio-atascos.md and SacredBild-skips.txt.
#include "dead_goal.h"

#include <cstdio>
#include <cstdlib>

using namespace DeadGoal;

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

static constexpr uint32_t H = 3600000;
static constexpr uint32_t MIN = 60000;

int main()
{
    // 1. A non-positive quest number changes nothing.
    {
        State k;
        const auto r = decide(0, 1000, std::nullopt, k);
        CHECK(r.kind == Kind::Ignored);
        CHECK(k.dead == 0 && k.until == 0);
        CHECK(decide(-5, 1000, std::nullopt, k).kind == Kind::Ignored);
    }
    // 2. The first time only counts: no wait set.
    {
        State k;
        const auto r = decide(15016, 5000, std::nullopt, k);
        CHECK(r.kind == Kind::First);
        CHECK(k.dead == 1 && k.until == 0);
    }
    // 3-8. Second to seventh time: 1 h, 2 h, 4 h, 12 h, 24 h, 24 h (cap).
    {
        State k;
        uint32_t now = 100000;
        std::optional<uint32_t> last;
        const uint32_t want[] = {0, 1, 2, 4, 12, 24, 24};
        for (int i = 0; i < 7; ++i)
        {
            const auto r = decide(15016, now, last, k);
            if (i == 0)
            {
                CHECK(r.kind == Kind::First);
            }
            else
            {
                CHECK(r.kind == Kind::Penalized);
                CHECK(r.hours == want[i]);
                CHECK(k.until == now + want[i] * H);
            }
            last = now;
            now += 20 * MIN;
        }
        CHECK(k.dead == 7);
    }
    // 7. Two warnings under 10 min apart count once; state untouched by the second.
    {
        State k;
        decide(402, 1000, std::nullopt, k);
        const auto r = decide(402, 1000 + 9 * MIN + 59000, 1000, k);
        CHECK(r.kind == Kind::Ignored);
        CHECK(k.dead == 1);
    }
    // 8. At exactly 10 min it counts again (the debounce is `<`).
    {
        State k;
        decide(402, 1000, std::nullopt, k);
        const auto r = decide(402, 1000 + 10 * MIN, 1000, k);
        CHECK(r.kind == Kind::Penalized);
        CHECK(k.dead == 2);
    }
    // 9. A penalty clears the cap's «back after N quests done» in favour of the hours.
    {
        State k;
        k.untilDone = 3;
        decide(1405, 0, std::nullopt, k);
        decide(1405, 11 * MIN, 0, k);
        CHECK(k.untilDone == 0);
    }
    // 10. `until` never ends as 0 (0 means no skip): a wrap onto 0 becomes 1.
    {
        State k;
        k.dead = 1;
        const uint32_t now = 0xFFFFFFFFu - H + 1u; // now + 1 h wraps to exactly 0
        const auto r = decide(51, now, std::nullopt, k);
        CHECK(r.kind == Kind::Penalized);
        CHECK(k.until == 1);
    }
    // 11. A clock that went back (now < lastAt) wraps unsigned and is not debounced (same as the game's DWORD maths).
    {
        State k;
        const auto r = decide(51, 1000, 5000, k);
        CHECK(r.kind == Kind::First);
        CHECK(k.dead == 1);
    }
    // 12. Quests do not share state: each has its own State.
    {
        State a, b;
        decide(15016, 0, std::nullopt, a);
        decide(15016, 11 * MIN, 0, a);
        decide(15042, 0, std::nullopt, b);
        CHECK(a.dead == 2 && b.dead == 1);
    }

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("dead_goal_test: all checks passed\n");
    return EXIT_SUCCESS;
}

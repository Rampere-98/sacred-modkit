// Tests for VisitAgain (src/game/visit_again.h): the wait before a DQ_ giver is gone to again grows with each visit.
// Build: g++ -std=c++20 -Isrc/game tests/visit_again_test.cpp -o visit_again_test && ./visit_again_test
#include "visit_again.h"

#include <cstdio>

using namespace VisitAgain;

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

static constexpr uint32_t MIN = 60000;
static constexpr uint32_t H = 60 * MIN;

int main()
{
    CHECK(waitMs(0) == 30 * MIN);
    CHECK(waitMs(1) == 2 * H);
    CHECK(waitMs(2) == 8 * H);
    CHECK(waitMs(3) == 24 * H);
    CHECK(waitMs(4) == 24 * H);
    CHECK(waitMs(1000) == 24 * H);
    CHECK(waitMs(2147483647) == 24 * H);
    // A negative count is the first visit.
    CHECK(waitMs(-1) == 30 * MIN);
    CHECK(waitMs(-100) == 30 * MIN);
    // Never over a day, and never shorter than the one before.
    for (int v = 0; v < 20; ++v)
    {
        CHECK(waitMs(v) <= 24 * H);
        CHECK(v == 0 || waitMs(v) >= waitMs(v - 1));
    }
    if (g_failed == 0)
    {
        std::printf("visit_again_test: all passed\n");
    }
    return g_failed == 0 ? 0 : 1;
}

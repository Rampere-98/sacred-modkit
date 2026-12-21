// Tests for StepRule (src/game/step_rule.h): the diagonal step of MapMemory::routeWithin.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/step_rule_test.cpp -o step_rule_test && ./step_rule_test
#include "step_rule.h"

#include <cstdio>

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
    CHECK(StepRule::diagonalOk(true, true, false));     // open corner: as before
    CHECK(!StepRule::diagonalOk(true, false, false));   // one wall: no squeeze
    CHECK(!StepRule::diagonalOk(false, true, false));
    CHECK(!StepRule::diagonalOk(false, false, false));  // two walls, not the start: no
    CHECK(StepRule::diagonalOk(false, false, true));    // out of the start tile with both sides walled: yes
    CHECK(StepRule::diagonalOk(true, false, true));
    if (g_failed)
    {
        std::printf("step_rule_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("step_rule_test: all passed\n");
    return 0;
}

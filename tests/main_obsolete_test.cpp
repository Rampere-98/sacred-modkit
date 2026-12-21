// Tests for MainObsolete (src/game/main_obsolete.h).
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/main_obsolete_test.cpp -o main_obsolete_test && ./main_obsolete_test
#include "main_obsolete.h"

#include <cstdio>
#include <cstdlib>

using namespace MainObsolete;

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
    CHECK(closedByDeath(31, true));       // Treville died in 51
    CHECK(closedByDeath(99, true));
    CHECK(!closedByDeath(31, false));     // 51 not done: he is alive
    CHECK(!closedByDeath(99, false));
    CHECK(!closedByDeath(54, true));      // another quest
    CHECK(!closedByDeath(15016, true));   // a side quest
    CHECK(!closedByDeath(0, true));
    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("main_obsolete_test: all passed\n");
    return EXIT_SUCCESS;
}

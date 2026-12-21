// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/fixed_rematch_test.cpp -o t && ./t
#include "fixed_rematch.h"

#include <cstdio>
#include <cstdlib>

using namespace FixedRematch;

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
    constexpr double T = 53.66563;
    // The thing chosen was id 0x566 at tile (2361,2331); the table shifted down one place: it is now 0x565.
    const std::vector<Record> table = {{0x564, true, int32_t(2300 * T), int32_t(2300 * T)},
                                       {0x565, true, int32_t(2361 * T), int32_t(2331 * T)},
                                       {0x566, true, int32_t(2390 * T), int32_t(2340 * T)}};
    CHECK(rematch(table, int32_t(2361 * T), int32_t(2331 * T)) == 0x565);
    // Nothing within 3 tiles: 0 (the thing is gone, as when a used stone is removed).
    CHECK(rematch(table, int32_t(2500 * T), int32_t(2500 * T)) == 0);
    // Not usable records are never chosen, even at the spot.
    const std::vector<Record> shut = {{0x1, false, int32_t(100 * T), int32_t(100 * T)}};
    CHECK(rematch(shut, int32_t(100 * T), int32_t(100 * T)) == 0);
    // Two near ones: the nearer wins.
    const std::vector<Record> two = {{0x10, true, int32_t(100 * T + 2 * T), int32_t(100 * T)},
                                     {0x11, true, int32_t(100 * T + 0.5 * T), int32_t(100 * T)}};
    CHECK(rematch(two, int32_t(100 * T), int32_t(100 * T)) == 0x11);
    if (g_failed)
    {
        std::printf("fixed_rematch_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("fixed_rematch_test: all passed\n");
    return EXIT_SUCCESS;
}

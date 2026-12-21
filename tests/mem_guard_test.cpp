// Tests for MemGuard::tooTightToLoad (src/game/mem_guard.h).
// Build: g++ -std=c++20 -Isrc/game tests/mem_guard_test.cpp -o mem_guard_test && ./mem_guard_test
// Figures from docs/Rendimiento-2026-12-16.md: the loads that crashed had 31 MB (A4) and under 111 MB (A5) in one
// piece; those that lived, 255 MB (A4) and 303 MB (A5) at least.
#include "mem_guard.h"

#include <cstdio>

using namespace MemGuard;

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
    // The two loads that killed the copies.
    CHECK(tooTightToLoad(31, 600));
    CHECK(tooTightToLoad(111, 700));
    // A fresh process and the first hours.
    CHECK(!tooTightToLoad(1006, 1500));
    CHECK(!tooTightToLoad(574, 900));
    // The edges.
    CHECK(tooTightToLoad(299, 1000));
    CHECK(!tooTightToLoad(300, 450));
    CHECK(tooTightToLoad(300, 449));
    // Much free in all but in small pieces.
    CHECK(tooTightToLoad(40, 1200));
    if (g_failed)
    {
        std::printf("mem_guard_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("mem_guard_test: all passed\n");
    return 0;
}

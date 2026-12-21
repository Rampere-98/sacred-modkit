// Tests for CloserFallback (src/game/closer_fallback.h).
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/closer_fallback_test.cpp -o closer_fallback_test && ./closer_fallback_test
#include "closer_fallback.h"

#include <cstdio>
#include <cstdlib>

using namespace CloserFallback;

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
    const Closer treville[] = {{2654, 3051}};
    const Closer three[] = {{3349, 2534}, {3300, 2725}, {3291, 2715}};   // quest 10: Romata, Kura, Aruka
    State s;
    // The compass is trusted until two empty arrivals.
    CHECK(pick(s, 3217, 2771, treville, 1, 3200, 2770) == -1);
    onEmptyArrival(s);
    CHECK(pick(s, 3217, 2771, treville, 1, 3200, 2770) == -1);
    onEmptyArrival(s);
    CHECK(pick(s, 3217, 2771, treville, 1, 3200, 2770) == 0);     // the sergeant, 570 tiles off
    // Visited with nothing there: none left.
    onVisited(s, 0);
    CHECK(pick(s, 3217, 2771, treville, 1, 2654, 3051) == -1);
    // A closer at the compass goal is the same place: skipped.
    State t; onEmptyArrival(t); onEmptyArrival(t);
    const Closer same[] = {{3220, 2775}};
    CHECK(pick(t, 3217, 2771, same, 1, 3000, 2700) == -1);
    // Several closers (class variants): the nearest to the hero first, then the next.
    State u; onEmptyArrival(u); onEmptyArrival(u);
    CHECK(pick(u, 3000, 2000, three, 3, 3295, 2720) == 2);        // Aruka (3291,2715): nearest
    onVisited(u, 2);
    CHECK(pick(u, 3000, 2000, three, 3, 3295, 2720) == 1);        // then Kura
    onVisited(u, 1);
    CHECK(pick(u, 3000, 2000, three, 3, 3295, 2720) == 0);        // then Romata
    onVisited(u, 0);
    CHECK(pick(u, 3000, 2000, three, 3, 3295, 2720) == -1);
    // No data: nothing to do.
    CHECK(pick(u, 3000, 2000, nullptr, 0, 3295, 2720) == -1);
    // Two closers at the same distance from the hero: the first of the list wins (a stable order).
    State w; onEmptyArrival(w); onEmptyArrival(w);
    const Closer twin[] = {{3100, 2000}, {3100, 2000}};
    CHECK(pick(w, 3000, 3000, twin, 2, 3100, 2100) == 0);
    // The empty-arrival count saturates and still triggers the fallback.
    State x;
    for (int i = 0; i < 5000; ++i) { onEmptyArrival(x); }
    CHECK(x.empty == 1000 && pick(x, 3000, 3000, twin, 2, 3100, 2100) == 0);
    // Out of range visit marks are ignored.
    State v; onVisited(v, -1); onVisited(v, 40); CHECK(v.tried == 0);
    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("closer_fallback_test: all passed\n");
    return EXIT_SUCCESS;
}

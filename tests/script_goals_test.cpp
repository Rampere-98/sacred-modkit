// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/script_goals_test.cpp -o t && ./t
#include "script_goals.h"

#include <cstdio>
#include <cstdlib>

using namespace ScriptGoals;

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
    const std::vector<Spot> all = {{10261, 4127, 674}, {10261, 4117, 665}, {10261, 4121, 661}, {1405, 6110, 3111}};
    Spot s{};
    // 10261 from the journal's centre: the nearest to the hero (at the centre) is a guard spawn (33.5 tiles against 37.1 and
    // 45.5), then the others.
    CHECK(nextSpot(all, 10261, 4084, 659, 4084, 659, {}, 8.0, 60.0, &s) && s.x == 4117 && s.y == 665);
    // Guards visited: the woman is next (the room the hero never entered).
    CHECK(nextSpot(all, 10261, 4084, 659, 4118, 664, {{10261, 4121, 661}, {10261, 4117, 665}}, 8.0, 60.0, &s) && s.x == 4127 &&
          s.y == 674);
    // Straight after a hold (A5 03:19: the hero stands at the first spot, 4117,665, held there): the next spot is the
    // woman's, at once, from where the hero stands; the guard at 4121,661 lies within doneRadius of the first.
    CHECK(nextSpot(all, 10261, 4084, 659, 4117, 665, {{10261, 4117, 665}}, 8.0, 60.0, &s) && s.x == 4127 && s.y == 674);
    // The woman's spot held too: nothing left after the hold (the caller keeps its old way).
    CHECK(!nextSpot(all, 10261, 4084, 659, 4127, 674, {{10261, 4117, 665}, {10261, 4127, 674}}, 8.0, 60.0, &s));
    // All visited: nothing left, the caller goes back to its old behaviour.
    CHECK(!nextSpot(all, 10261, 4084, 659, 4127, 674, {{10261, 4127, 674}, {10261, 4121, 661}}, 8.0, 60.0, &s));
    // Another quest's spot is never offered; a spot far from the circle is another stage.
    CHECK(!nextSpot(all, 1405, 4084, 659, 4084, 659, {}, 8.0, 60.0, &s));
    CHECK(nextSpot(all, 1405, 6110, 3120, 6000, 3100, {}, 8.0, 60.0, &s) && s.y == 3111);
    // The border of maxTiles: 60.0 is in, 60.01 is out.
    const std::vector<Spot> edge = {{7, 1060, 1000}, {8, 1060, 1000}};
    CHECK(nextSpot(edge, 7, 1000, 1000, 1000, 1000, {}, 8.0, 60.0, &s) && s.x == 1060);
    CHECK(!nextSpot(edge, 8, 1000, 1000, 1000, 1000, {}, 8.0, 59.99, &s));
    // Two spots at the same distance from the hero: the first of the table wins (a stable order).
    const std::vector<Spot> twin = {{9, 1010, 1000}, {9, 990, 1000}};
    CHECK(nextSpot(twin, 9, 1000, 1000, 1000, 1000, {}, 5.0, 60.0, &s) && s.x == 1010);
    // A spot within doneRadius of a visited one is visited too; another quest's visit does not count.
    CHECK(!nextSpot(twin, 9, 1000, 1000, 1000, 1000, {{9, 1000, 1000}}, 20.0, 60.0, &s));
    CHECK(nextSpot(twin, 9, 1000, 1000, 1000, 1000, {{5, 1000, 1000}}, 20.0, 60.0, &s));
    if (g_failed)
    {
        std::printf("script_goals_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("script_goals_test: all passed\n");
    return EXIT_SUCCESS;
}

// Tests for LookWait (src/game/look_wait.h).
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/look_wait_test.cpp -o look_wait_test && ./look_wait_test
#include "look_wait.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace LookWait;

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
    Seen none;
    CHECK(over(0, none) == End::None);
    CHECK(over(kMaxMs - 1, none) == End::None);
    CHECK(over(kMaxMs, none) == End::Timeout);
    CHECK(over(kMaxMs + 5000, none) == End::Timeout);

    Seen fight;
    fight.fight = true;
    CHECK(over(2000, fight) == End::Fight);
    Seen loot;
    loot.loot = true;
    CHECK(over(2000, loot) == End::Loot);
    Seen sign;
    sign.sign = true;
    CHECK(over(2000, sign) == End::Sign);
    Seen journal;
    journal.journal = true;
    CHECK(over(2000, journal) == End::Journal);

    Seen all{true, true, true, true};
    CHECK(over(40000, all) == End::Journal);   // the journal first, even past the cap
    Seen fl{true, true, false, false};
    CHECK(over(100, fl) == End::Fight);        // a fight before loot

    CHECK(std::strcmp(name(End::Timeout), "the 30 s cap") == 0);
    CHECK(std::strcmp(name(End::None), "still waiting") == 0);

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("look_wait_test: all passed\n");
    return EXIT_SUCCESS;
}

// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/quest_fetch_test.cpp -o t && ./t
#include "quest_fetch.h"

#include <cstdio>
#include <cstdlib>

using namespace QuestFetch;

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
    CHECK(next(true, 13.0, 0) == Step::LeaveToLoot);        // the loot scan has it
    CHECK(next(false, 13.0, 0) == Step::WalkToIt);          // 15016: bc7 seen at 13 tiles, never listed
    CHECK(next(false, 13.0, 89999) == Step::WalkToIt);
    CHECK(next(false, 13.0, 90000) == Step::GiveUp);
    CHECK(next(false, 120.0, 0) == Step::LeaveToLoot);      // not loaded yet: keep travelling
    CHECK(next(false, 1.0, 200000) == Step::LeaveToLoot);   // next to it
    if (g_failed)
    {
        std::printf("quest_fetch_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("quest_fetch_test: all passed\n");
    return EXIT_SUCCESS;
}

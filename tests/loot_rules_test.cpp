// Tests for LootRules (loot_rules.h). Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/loot_rules_test.cpp -o t && ./t
#include "loot_rules.h"

#include <cstdio>
#include <cstdlib>

using namespace LootRules;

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
    // A white weapon with plenty of gold is left lying...
    CHECK(leftByGrade(false, true, false, true, false, false));
    // ...unless it is a quest item: Galadius's axe 12bf, the Rock Splitter 2bf0, the blacksmith's sword 53e0.
    CHECK(!leftByGrade(true, true, false, true, false, false));
    // The grade test's other exits keep their meaning.
    CHECK(!leftByGrade(false, false, false, true, false, false));  // gold short
    CHECK(!leftByGrade(false, true, true, true, false, false));    // dropped gold
    CHECK(!leftByGrade(false, true, false, false, false, false));  // not equipment
    CHECK(!leftByGrade(false, true, false, true, true, false));    // the hero's own weapon
    CHECK(!leftByGrade(false, true, false, true, false, true));    // the grade is wanted
    // Full backpack.
    CHECK(whenPackFull(false, false, false, false) == WhenFull::Take);
    CHECK(whenPackFull(true, false, true, false) == WhenFull::Take);      // gold goes to the purse
    CHECK(whenPackFull(true, false, false, false) == WhenFull::Leave);    // a plain item
    CHECK(whenPackFull(true, false, false, true) == WhenFull::AskRoom);   // equipment, as today
    CHECK(whenPackFull(true, true, false, false) == WhenFull::AskRoom);   // the medicine bag (15016): room is made
    CHECK(whenPackFull(true, true, false, true) == WhenFull::AskRoom);
    if (g_failed)
    {
        std::printf("loot_rules_test: %d failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("loot_rules_test: all passed\n");
    return EXIT_SUCCESS;
}

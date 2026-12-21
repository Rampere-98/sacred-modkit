// MainObsolete: a main quest the story has made impossible (only std; unit-tested in CI: tests/main_obsolete_test.cpp).
// Case: A5 (dark elf) keeps main quest 31 in the book for 30 h while main quests 51-54 are already being followed: its
// goal came to nothing 12 times (DeadGoal). docs/Sacred/Misiones-principales-zona.tsv: main 51 "The Way to Wyvern Pass"
// and 52 have as destination "Treville, dying Valor soldier" (2708,4244): the sergeant dies there. The quests whose
// only destination is Treville alive (31, 99 "For King and Country") cannot be closed once 51 is done.
#pragma once

#include <cstdint>

namespace MainObsolete
{
    inline bool closedByDeath(int32_t number, bool done51)
    {
        return done51 && (number == 31 || number == 99);
    }
} // namespace MainObsolete

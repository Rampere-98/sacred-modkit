#pragma once
// The pure rules of AutoAttack::judgeZone (auto_attack.cpp): thresholds only, no world reads, no globals, so they
// are unit-tested outside the game (tests/zone_rules_test.cpp, CI job "unit-tests").
namespace ZoneRules
{
    // A side quest from a region 5+ levels below the hero is not a reason to stay (A5 level 15, 2026-11-14).
    inline constexpr bool outgrown(bool mainQuest, int zoneHi, int heroLevel)
    {
        return !mainQuest && zoneHi + 5 <= heroLevel;
    }

    // Enemies of a fitting level: not far above (lo <= hero + 5) and not far below (hi + 4 >= hero; a level 11 Dwarf
    // in a 1-4 region gave next to nothing).
    inline constexpr bool enemiesFit(int lo, int hi, int heroLevel)
    {
        return lo <= heroLevel + 5 && hi + 4 >= heroLevel;
    }

    // Worth staying: a quest goal, three or more fitting enemies, or a chest not yet opened.
    inline constexpr bool worthStaying(int quests, int enemies, int chests)
    {
        return quests > 0 || enemies >= 3 || chests > 0;
    }

    // A chest only counts while the region is not outgrown: the same 5-level cut as for side quests. Without it a
    // chest left in a low region keeps "worth staying" true for the whole time the hero is there (A4 18-12: 860
    // verdicts with 0 goals, 0 enemies, 1 chest, hero 5+ levels above the region). Quests and enemies are unaffected.
    inline constexpr int chestsCounted(int chests, int zoneHi, int heroLevel)
    {
        return zoneHi + 5 <= heroLevel ? 0 : chests;
    }

    // Not back to a region far below the hero for a quest merely offered (a report is still handed in; the caller
    // checks that).
    inline constexpr bool signRegionTooLow(int signHi, int heroLevel)
    {
        return signHi + 5 <= heroLevel;
    }
} // namespace ZoneRules

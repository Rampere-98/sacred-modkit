#pragma once
// LootRules: when a quest item lying in the world may be left there (only bool/enum, unit-tested in CI:
// tests/loot_rules_test.cpp). acceptLoot (auto_attack.cpp ~634) leaves equipment below the asked grade lying and, with
// the backpack full, every item. A quest's axe or sword is equipment: 15054 (Galadius's axe), 15042 (Rock Splitter) and
// 154 (the blacksmith's sword) were never picked up in 16-18-12 (A4: 12bf and 2bf0; A5: 53e0 and 3493, «white below the
// grade asked for, left lying»), docs/propuestas/misiones-que-no-avanzan.md.
namespace LootRules
{
    // The grade filter leaves the item lying: equipment of a grade not asked for, never a quest item, never the
    // hero's own weapon, never dropped gold (`keepByGrade`: the caller's existing grade test).
    inline constexpr bool leftByGrade(bool questItem, bool goldEnough, bool droppedGold, bool equipment, bool heroWeapon,
                                      bool keepByGrade)
    {
        return !questItem && goldEnough && !droppedGold && equipment && !heroWeapon && !keepByGrade;
    }

    enum class WhenFull
    {
        Take,           // not blocked by the full backpack (dropped gold goes to the purse)
        AskRoom,        // left lying, but Gear is asked to drop its worst sellable piece for it
        Leave           // left lying
    };

    // The backpack full: a quest item or a piece of equipment asks for room; dropped gold is taken; the rest stays.
    inline constexpr WhenFull whenPackFull(bool packFull, bool questItem, bool droppedGold, bool equipment)
    {
        if (!packFull || droppedGold)
        {
            return WhenFull::Take;
        }
        return questItem || equipment ? WhenFull::AskRoom : WhenFull::Leave;
    }
} // namespace LootRules

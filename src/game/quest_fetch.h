#pragma once
// QuestFetch: what to do about a quest's thing to fetch that the generic loot scan never lists (pure, unit-tested in CI:
// tests/quest_fetch_test.cpp). 15016 (the medicine bag `bc7`, A4+A5 2026-12-16..18): «the quest's bc7 is a quest item to
// fetch … collected on the spot» 17 times, never one `loot about (bc7)` nor `collect bc7`; the hero stays 6-22 tiles off
// (the goal tile is not walkable) and ends in the 6-min «a goal never met» park. The thing is looked for by the loot scan
// only; when that does not list it, nobody walks to it. This decides the step from what the agent knows.
#include <cstdint>

namespace QuestFetch
{
    enum class Step
    {
        LeaveToLoot,   // the loot scan has it (or it is not near yet): nothing to do
        WalkToIt,      // known, not listed as loot, within reach: walk next to it
        GiveUp         // tried long enough: park the goal
    };

    constexpr double kWalkWithinTiles = 40.0;   // the object is loaded (the game streams about this far)
    constexpr uint32_t kWalkMs = 90000;          // 90 s of trying to get next to it
    constexpr double kDoneWithinTiles = 1.5;     // next to it: the pickup click is the loot's/quest's own

    inline constexpr Step next(bool listedAsLoot, double tilesToIt, uint32_t triedMs)
    {
        if (listedAsLoot || tilesToIt > kWalkWithinTiles)
        {
            return Step::LeaveToLoot;
        }
        if (tilesToIt <= kDoneWithinTiles)
        {
            return Step::LeaveToLoot;
        }
        return triedMs >= kWalkMs ? Step::GiveUp : Step::WalkToIt;
    }
} // namespace QuestFetch

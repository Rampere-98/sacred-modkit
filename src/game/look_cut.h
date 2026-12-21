// LookCut: how long the agent looks around a quest's goal before giving up, by what the goal can offer (only std;
// unit-tested in CI: tests/look_cut_test.cpp). Wired in AutoAttack's «at the quest's goal: looking around it» block.
// Data (A4/A5 logs, 16-18 Dec): of 160 / 314 looks, only 11 / 32 ended in a talk or a journal step; indoors the 30 s
// wait gave 5 / 5 of 102 / 184 (3 / 2 of them within 10 s); outdoors every talk after 120 s but two came from the
// escort 202 (docs/propuestas/sin-dueno-2026-12-21.md, §1).
#pragma once

#include <cstdint>

namespace LookCut
{
    inline constexpr uint32_t kIndoorQuietMs = 8000;     // the wait when nothing around can answer
    inline constexpr uint32_t kIndoorFullMs = 30000;     // as it was (a sign, a creature, an escort)
    inline constexpr uint32_t kOutdoorQuietMs = 120000;  // the look outdoors when it can only be a place
    inline constexpr uint32_t kOutdoorFullMs = 360000;   // as it was (the «6 min around the goal» rule)

    struct Goal
    {
        bool escort = false;        // quest kind escort (202): the one escorted answers late
        bool kill = false;          // a kill quest: the fights around the goal are what it asks for
        bool creatureGoal = false;  // the goal names a creature (who != 0xFFFFFFFF)
        bool signNear = false;      // a quest sign (?!, !, ?) within 60 tiles of the hero
        bool creatureNear = false;  // a quest creature of this goal seen and not spoken to
    };

    // The 30 s standing wait inside a house.
    inline uint32_t indoorWaitMs(const Goal& g)
    {
        return (g.escort || g.creatureGoal || g.signNear || g.creatureNear) ? kIndoorFullMs : kIndoorQuietMs;
    }

    // The look outdoors before the goal is left (blockTile + deadGoal).
    inline uint32_t outdoorLimitMs(const Goal& g)
    {
        return (g.escort || g.kill || g.creatureGoal || g.signNear || g.creatureNear) ? kOutdoorFullMs : kOutdoorQuietMs;
    }
} // namespace LookCut

#pragma once
// ScriptGoals: where a quest's script puts its target (DefPos `pos_ziel*`, `pos_boss*`, `pos_*Spawn*`, captives), against the
// journal's circle. Pure and unit-tested in CI (tests/script_goals_test.cpp).
// Why (the stuck solver, 2026-12-21, A5 maps): 10261 «La mujer secuestrada» was sought at the journal's centre 4084,659 («at
// 4084,659 by the quest's centre and nothing: 60 s», 10:43:45, x42 orders) while the script spawns the woman at 4127,674 and
// two guards at 4117,665 / 4121,661, 43 tiles off; the door 4127,670 of her room was opened at 10:39:21 and the room's cells
// (4123..4131 x 672..686) were never stepped on.
// Scope (review 21-12, G3): only spots within maxTiles (60) of the journal's centre are offered. The same table puts 1113's
// thief at 4313,355, 1103's at 4043,329, 1405's captives at 6110,3111 and 1302's arena at 2644,2004, but the journal's
// centres for those are 3000, 2000, 260 and 2800 tiles off (or on another floor): they are other stages and never chosen.
// So this helps 10261, and possibly 1903 and 15048, not those. The table has no layer: the caller uses it on layer 0 only.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ScriptGoals
{
    struct Spot
    {
        int quest;
        int x, y;
    };

    // The script spot nearest the hero that is outside `doneRadius` tiles of every spot already visited and within `maxTiles`
    // of the journal's centre (a spot far from the circle belongs to another stage). Returns false when none is left.
    inline bool nextSpot(const std::vector<Spot>& all, int quest, int centreX, int centreY, int heroX, int heroY,
                         const std::vector<Spot>& visited, double doneRadius, double maxTiles, Spot* out)
    {
        bool found = false;
        double bestD = 1e18;
        for (const Spot& s : all)
        {
            if (s.quest != quest)
            {
                continue;
            }
            if (std::hypot(double(s.x - centreX), double(s.y - centreY)) > maxTiles)
            {
                continue;
            }
            bool seen = false;
            for (const Spot& v : visited)
            {
                seen = seen || (v.quest == quest && std::hypot(double(s.x - v.x), double(s.y - v.y)) <= doneRadius);
            }
            if (seen)
            {
                continue;
            }
            const double d = std::hypot(double(s.x - heroX), double(s.y - heroY));
            if (d < bestD)
            {
                bestD = d;
                *out = s;
                found = true;
            }
        }
        return found;
    }
} // namespace ScriptGoals

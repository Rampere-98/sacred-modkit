#pragma once
// FixedRematch: a fixed thing (a herb, a well, a stone, a chest of the world's table) whose table shifted is looked for again
// by place instead of being dropped. Pure, unit-tested in CI (tests/fixed_rematch_test.cpp).
// Evidence (A4 + A5 logs of the 16-18 Dec, dll b681714a, 2026-12-21): «fixed thing N is another one now (its table shifted),
// left» 81 times in A4 and 96 in A5; with a quest as the current goal: 15051 (11+3), 15042 (7), 15049 (5), 15061 (4), 1701 (3),
// 2503 (4), 1202 (80000566 and 80000568 at the herbs' place 2361,2331, 16:36:58 and 16:37:05, then 8 min «looking around it»
// and «stuck guard» without taking anything). lootDone (auto_attack.cpp ~860) drops the thing at once when the record the
// id names now stands more than 3 tiles from where the hero chose it, and marks nothing (g_lootStale).
// Hypothesis, not proved: the quest's thing is one of the fixed records that moved down one place when another was removed.
#include <cmath>
#include <cstdint>
#include <vector>

namespace FixedRematch
{
    struct Record
    {
        uint32_t id;
        bool usable;    // kFixedKind == kFixedUsable
        int32_t x, y;   // world units
    };

    // The id of the usable record nearest to (wantX, wantY) within `maxTiles` tiles, or 0 if there is none. `tile` = world
    // units per tile (53.66563 for fixed things). Ties go to the lower id (the table is read in order).
    inline uint32_t rematch(const std::vector<Record>& table, int32_t wantX, int32_t wantY, double maxTiles = 3.0,
                            double tile = 53.66563)
    {
        uint32_t best = 0;
        double bestD = maxTiles * tile + 1.0;
        for (const Record& r : table)
        {
            if (!r.usable)
            {
                continue;
            }
            const double d = std::hypot(double(r.x - wantX), double(r.y - wantY));
            if (d <= maxTiles * tile && d < bestD)
            {
                bestD = d;
                best = r.id;
            }
        }
        return best;
    }
} // namespace FixedRematch

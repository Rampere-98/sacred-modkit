#pragma once
// ScriptFoes: where a quest's SCRIPT puts enemies (DefPos spots named gegner / boss / enemy / guard / priester / schergen /
// soldat / magier), and whether the hero near such a spot should seek the fights there instead of keeping clear of them. Pure
// and unit-tested in CI (tests/script_foes_test.cpp). Wired in AutoAttack::roam («at the quest's goal» block): it only
// switches the seek on (g_questSeekUntil); the target code's own filters decide whom to fight.
// Evidence (A4 + A5 logs, 2026-12-21, docs/propuestas/misiones-que-no-avanzan.md §30): «N hostile near, not after the hero
// yet: exploring around them» 184 times while 10261 was current (its guards at 4117,665 and 4121,661 never fought, the woman
// 5 tiles behind them never reached), 31 for 1202, 19 for 1113, 12 for 1111, 11 for 1701, 49 for 15049: the avoidance is off
// only while g_questSeekUntil runs, and that is set only when the Lore text reads as a kill (10261 reads «sin saber»).
// Only the spots' NAMES say who is an enemy: the script's kind of quest (F/K/N/T) is an inference and is not used here.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

namespace ScriptFoes
{
    struct Spot
    {
        int quest;
        int x, y;               // tiles
        const char* name;
    };

    inline constexpr double kSeekTiles = 45.0;      // the hero this near a foe spot of its quest: the fights there are sought
                                                    // (30 left 10261's journal centre, 33.5 tiles from its guards, outside)
    inline constexpr double kFoeSpotTiles = 20.0;   // a foe this near a foe spot of the quest is the quest's

    inline bool containsNoCase(std::string_view hay, std::string_view needle)
    {
        const auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        return it != hay.end();
    }

    // Names of DefPos spots where the script puts enemies (the giver's `auftrag` and the quest's goal `ziel`/`frau` are not).
    inline bool isFoeSpotName(std::string_view n)
    {
        static constexpr std::string_view kFoe[] = {"gegner", "boss", "enemy", "guard", "priester", "schergen", "soldat", "magier"};
        for (std::string_view f : kFoe)
        {
            if (containsNoCase(n, f))
            {
                return true;
            }
        }
        return false;
    }

    // The index of the quest's foe spot nearest the hero within `radius` tiles; -1 when there is none.
    inline int seekSpot(int quest, int heroX, int heroY, const std::vector<Spot>& spots, double radius = kSeekTiles)
    {
        int best = -1;
        double bestD = 1e18;
        for (size_t i = 0; i < spots.size(); ++i)
        {
            const Spot& s = spots[i];
            if (s.quest != quest || !isFoeSpotName(s.name))
            {
                continue;
            }
            const double d = std::hypot(static_cast<double>(s.x - heroX), static_cast<double>(s.y - heroY));
            if (d <= radius && d < bestD)
            {
                bestD = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    // Index of the foe nearest the hero among those within `foeRadius` tiles of a foe spot of the quest; -1 if none.
    // `foes` are tile positions.
    inline int pickFoe(int quest, const std::vector<Spot>& spots, const std::vector<std::pair<int, int>>& foes, int heroX,
                       int heroY, double foeRadius = kFoeSpotTiles)
    {
        int best = -1;
        double bestD = 1e18;
        for (size_t i = 0; i < foes.size(); ++i)
        {
            bool atSpot = false;
            for (const Spot& s : spots)
            {
                if (s.quest == quest && isFoeSpotName(s.name) &&
                    std::hypot(static_cast<double>(s.x - foes[i].first), static_cast<double>(s.y - foes[i].second)) <= foeRadius)
                {
                    atSpot = true;
                    break;
                }
            }
            const double d = std::hypot(static_cast<double>(foes[i].first - heroX), static_cast<double>(foes[i].second - heroY));
            if (atSpot && d < bestD)
            {
                bestD = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }
} // namespace ScriptFoes

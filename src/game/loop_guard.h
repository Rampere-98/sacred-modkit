// LoopGuard: the pure rule that bars a thing used again and again to no end (only std, unit-tested in CI:
// tests/loop_guard_test.cpp). Two loops of 2026-12-16..18 (docs/Atascos-2026-12-16.md): A5 bounced 166 min between the
// two ends of a portal (each side «shut in, the quest outside», each taking its own way out), and 143 min turning
// among the four ways into one house for a goal it never got nearer to.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace LoopGuard
{
    struct Use
    {
        uint64_t key = 0;
        uint32_t at = 0;     // tick count, ms; differences are taken unsigned, so a wrap is harmless
    };

    // A use noted, the oldest dropped past `cap`.
    inline void note(std::vector<Use>& uses, uint64_t key, uint32_t now, size_t cap = 64)
    {
        uses.push_back(Use{key, now});
        if (uses.size() > cap)
        {
            uses.erase(uses.begin(), uses.begin() + static_cast<std::ptrdiff_t>(uses.size() - cap));
        }
    }

    // True when `key` was used `maxUses` times within `windowMs` and the last of those lies within `barMs` of `now`.
    // `uses` is in the order noted (oldest first).
    inline bool barred(const std::vector<Use>& uses, uint64_t key, uint32_t now, int maxUses, uint32_t windowMs,
                       uint32_t barMs)
    {
        if (maxUses <= 0)
        {
            return false;
        }
        std::vector<uint32_t> at;
        for (const Use& u : uses)
        {
            if (u.key == key)
            {
                at.push_back(u.at);
            }
        }
        const size_t n = static_cast<size_t>(maxUses);
        for (size_t i = n - 1; i < at.size(); ++i)
        {
            if (at[i] - at[i - (n - 1)] <= windowMs && now - at[i] < barMs)
            {
                return true;
            }
        }
        return false;
    }

    // A way out (a portal's end, a pad, a door) taken three times in 10 min is a bounce: left 30 min.
    inline bool wayOutBarred(const std::vector<Use>& uses, uint64_t key, uint32_t now)
    {
        return barred(uses, key, now, 3, 600000, 1800000);
    }

    // Twelve walks to a way in for the same goal in 30 min (three rounds of a house's four doors): left 60 min.
    inline bool entrancesBarred(const std::vector<Use>& uses, uint64_t goalKey, uint32_t now)
    {
        return barred(uses, goalKey, now, 12, 1800000, 3600000);
    }

    // Twelve shut doors used near the same goal in 30 min (a town's doors in turn): left an hour.
    inline bool goalDoorsBarred(const std::vector<Use>& uses, uint64_t goalKey, uint32_t now)
    {
        return barred(uses, goalKey, now, 12, 1800000, 3600000);
    }
}

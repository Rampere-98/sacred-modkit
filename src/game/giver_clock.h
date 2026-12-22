// GiverClock: the pure rule that leaves a quest giver the hero cannot reach (only std, unit-tested in CI:
// tests/giver_clock_test.cpp). The 20 min a giver was followed ran with no look at the distance: a giver 2600 tiles off
// (86-115 tiles/min on A4/A5) needs 23-30 min, so the hero was turned back on its way (docs/Revision-2026-12-16.md,
// «prueba 22-12», point 1). Now the 20 min restart each time the hero gets 40 tiles nearer than ever, and a total cap
// of 60 min bounds a giver that is approached at a crawl.
#pragma once

#include <cstdint>
#include <limits>

namespace GiverClock
{
    struct State
    {
        double best = std::numeric_limits<double>::infinity();     // the least distance seen, tiles (first look: its own)
        uint32_t spentMs = 0;                                      // followed since the last progress
        uint32_t totalMs = 0;                                      // followed in all
    };

    inline constexpr double kProgress = 40.0;                      // tiles nearer than `best` that count as progress
    inline constexpr uint32_t kLimitMs = 20u * 60000u;             // without progress
    inline constexpr uint32_t kCapMs = 60u * 60000u;               // in all

    // True when the giver is to be left: the time since the last progress or the total is over its limit.
    inline bool over(const State& s, uint32_t limit = kLimitMs, uint32_t cap = kCapMs)
    {
        return s.spentMs > limit || s.totalMs > cap;
    }

    // One pass: `off` the distance to the giver in tiles, `dtMs` the time followed since the last pass (30 s at most).
    // True = leave the giver. `best` only ever goes down, so a way that turns back does not restart the clock.
    inline bool step(State& s, double off, uint32_t dtMs, double progress = kProgress, uint32_t limit = kLimitMs,
                     uint32_t cap = kCapMs)
    {
        s.totalMs += dtMs;
        s.spentMs += dtMs;
        if (off + progress < s.best)
        {
            s.best = off;
            s.spentMs = 0;
        }
        return over(s, limit, cap);
    }
}

// LookWait: why the 30 s of standing at a goal inside a house (the look-around's first half minute, auto_attack.cpp «30 s
// standing at the goal first») ended, so the next analysis can tell how many of those 0.81 h (A4) / 1.36 h (A5) are idle
// (only std, unit-tested in CI: tests/look_wait_test.cpp). First step: MEASURE only (the log line); the early exit stays
// off until the numbers say it pays (docs/propuestas/look-cableado.md).
#pragma once

#include <cstdint>

namespace LookWait
{
    inline constexpr uint32_t kMaxMs = 30000;   // the wait's cap, as it is

    // What happened since the wait began.
    struct Seen
    {
        bool fight = false;      // a target was taken (g_lastTargetAt moved)
        bool loot = false;       // a collect started
        bool journal = false;    // a quest was done or failed (g_questsDoneAt moved)
        bool sign = false;       // a quest sign not spoken to yet within 30 tiles
    };

    enum class End : uint8_t
    {
        None,        // the wait goes on
        Timeout,     // the cap
        Fight,
        Loot,
        Journal,
        Sign
    };

    // The wait's state now: the reason it is over, or None while it goes on. The order is the order of what a player
    // would answer first: the journal, a sign, a fight, loot; the cap last.
    inline End over(uint32_t elapsedMs, const Seen& s)
    {
        if (s.journal)
        {
            return End::Journal;
        }
        if (s.sign)
        {
            return End::Sign;
        }
        if (s.fight)
        {
            return End::Fight;
        }
        if (s.loot)
        {
            return End::Loot;
        }
        return elapsedMs >= kMaxMs ? End::Timeout : End::None;
    }

    inline const char* name(End e)
    {
        switch (e)
        {
        case End::Timeout: return "the 30 s cap";
        case End::Fight: return "a fight";
        case End::Loot: return "loot to collect";
        case End::Journal: return "the journal moved";
        case End::Sign: return "a quest sign near";
        default: return "still waiting";
        }
    }
} // namespace LookWait

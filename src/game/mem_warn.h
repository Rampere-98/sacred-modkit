#pragma once

// MemWarn: an early warning before the address space is too tight to load a save in place (MemGuard: largest free piece
// under 300 MB or all free under 450 MB). Read the free address space now and then (every save, every load, every 5 min),
// keep the last three readings, and ask for a save and a clean close while the hero is calm, instead of finding out in
// the middle of a death or a stuck reload. Pure decision code, only std (and MemGuard, also pure), tests in
// tests/mem_warn_test.cpp; wiring in docs/propuestas/mem_warn-cableado.md.
//
// Calibrated on the 723 readings of A4 (47 h) and A5 (63 h), b681714a: the largest piece does not fall in a line, it
// drops in steps (590 -> 526 -> 366 -> 256 -> 63 -> 31 in A4; 367 -> 207 -> 111 in A5) and sometimes comes back up
// (A5: 175 -> 303 -> 367 once a block was freed). Both copies lived hours under 300 MB, so 300 is no wall, only where
// a load in place kills (the two c0000005 of 2026-12-18 came 4-6 s after a stuck reload at 31 MB and 111 MB). A warning
// at 400 MB comes 17 h (A4: first under 400 at hour 8.2, first under 300 at hour 25.0) and 0.6 h (A5: 28.5 and 29.1)
// before the first reading under 300, and 38 h and 34 h before the end.
#include "mem_guard.h"

#include <cstddef>
#include <cstdint>

namespace MemWarn
{
    constexpr uint32_t kWarnLargestMb = 400;     // the newest reading's largest piece under this: close soon
    constexpr uint32_t kWarnTotalMb = 550;       // ... or all free under this with the largest under kWarnTotalLargestMb
    constexpr uint32_t kWarnTotalLargestMb = 500;
    constexpr uint32_t kProjectFromMb = 600;     // a fall over three readings is projected only from here down
    constexpr uint32_t kProjectToMb = 300;       // ... and warns when the projection is under the load's limit
    constexpr uint32_t kMinUptimeMs = 30u * 60u * 1000u;     // a young process is never closed for this (no restart loops)
    constexpr uint32_t kCalmFightMs = 20u * 1000u;           // no fight within this
    constexpr uint32_t kCalmLoadMs = 120u * 1000u;           // nor a load or a save within this
    constexpr uint32_t kSoonWaitMs = 30u * 60u * 1000u;      // CloseSoon waits this long for a calm moment, then closes
    constexpr uint32_t kNowWaitMs = 5u * 60u * 1000u;        // CloseNow waits this long

    constexpr uint32_t kExitWaitMs = 10u * 60u * 1000u;      // the clean close waits this long for its save
    constexpr uint32_t kExitWaitMaxMs = 30u * 60u * 1000u;   // ... and up to this while a load in place still fits

    struct Reading
    {
        uint32_t largestMb;
        uint32_t totalMb;
    };

    // The clean close's save has not been made after waitedMs (a fight, a closed area): end without it now?
    inline bool giveUpSave(uint32_t waitedMs, Reading now)
    {
        if (waitedMs < kExitWaitMs)
        {
            return false;
        }
        return waitedMs >= kExitWaitMaxMs || MemGuard::tooTightToLoad(now.largestMb, now.totalMb);
    }

    // The last three readings, oldest first; n counts how many are filled (0..3).
    struct Window
    {
        Reading r[3];
        uint32_t n;
        uint32_t lastAtMs;   // tick of the newest reading (pushAt)
    };

    constexpr uint32_t kSameReadingMs = 60u * 1000u;    // a reading this soon after the last takes its place

    inline void push(Window& w, Reading reading)
    {
        if (w.n < 3)
        {
            w.r[w.n++] = reading;
            return;
        }
        w.r[0] = w.r[1];
        w.r[1] = w.r[2];
        w.r[2] = reading;
    }

    // As push, but a reading within kSameReadingMs of the last one replaces it: a save reads seconds after the
    // 5 min reading, and two equal readings in a row hid a fall from the projection (A4, 22-12 09:11: 463 and 463).
    inline void pushAt(Window& w, Reading reading, uint32_t nowMs)
    {
        if (w.n > 0 && nowMs - w.lastAtMs < kSameReadingMs)
        {
            w.r[w.n - 1] = reading;
        }
        else
        {
            push(w, reading);
        }
        w.lastAtMs = nowMs;
    }

    enum class Level : uint8_t
    {
        Ok,
        CloseSoon,   // save and close at the next calm moment (up to kSoonWaitMs)
        CloseNow     // a load in place would not be done: as soon as it is calm (up to kNowWaitMs)
    };

    inline Level assess(const Window& w)
    {
        if (w.n == 0)
        {
            return Level::Ok;
        }
        const Reading now = w.r[w.n - 1];
        const Reading before = w.n >= 2 ? w.r[w.n - 2] : now;
        const Reading first = w.n >= 3 ? w.r[0] : before;
        if (MemGuard::tooTightToLoad(now.largestMb, now.totalMb))
        {
            return Level::CloseNow;
        }
        // A piece freed since the last reading (A5 175 -> 303 -> 367): not the moment to close.
        if (now.largestMb > before.largestMb)
        {
            return Level::Ok;
        }
        if (now.largestMb < kWarnLargestMb)
        {
            return Level::CloseSoon;
        }
        if (now.totalMb < kWarnTotalMb && now.largestMb < kWarnTotalLargestMb)
        {
            return Level::CloseSoon;
        }
        // Falling over the three readings: the projection two readings on (the same fall again, half of it).
        if (w.n >= 3 && now.largestMb < kProjectFromMb && before.largestMb < first.largestMb &&
            now.largestMb < before.largestMb)
        {
            const uint32_t fall = first.largestMb - now.largestMb;
            const uint32_t half = fall / 2;
            if (now.largestMb < kProjectToMb + half)
            {
                return Level::CloseSoon;
            }
        }
        return Level::Ok;
    }

    // What the hero is doing, for the calm moment.
    struct Calm
    {
        bool alive;
        bool shopOrTalk;          // a shop open, a dialog, a talk
        bool worldChanging;       // a load, a portal, a level change under way
        uint32_t sinceFightMs;    // ms since the last fight
        uint32_t sinceActionMs;   // ms since the last save or load asked for
    };

    inline bool calm(const Calm& c)
    {
        return c.alive && !c.shopOrTalk && !c.worldChanging && c.sinceFightMs >= kCalmFightMs &&
               c.sinceActionMs >= kCalmLoadMs;
    }

    // Ask for the save and the clean close now? uptimeMs: the process's age; waitedMs: how long the level has stood.
    inline bool closeNow(Level level, const Calm& c, uint32_t uptimeMs, uint32_t waitedMs)
    {
        if (level == Level::Ok || uptimeMs < kMinUptimeMs)
        {
            return false;
        }
        const uint32_t limit = level == Level::CloseNow ? kNowWaitMs : kSoonWaitMs;
        if (calm(c))
        {
            return true;
        }
        // Not calm for that long (a hero that fights for half an hour): when it is alive, in the world and not
        // mid-fight, it goes anyway.
        return waitedMs >= limit && c.alive && !c.worldChanging && c.sinceFightMs >= 5u * 1000u;
    }
}

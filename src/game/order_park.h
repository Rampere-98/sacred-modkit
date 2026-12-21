// OrderPark: the pure rule of how long a quest of the order is parked after it was skipped with no step of its own
// done (only std, unit-tested in CI: tests/order_park_test.cpp). docs/Atascos-2026-12-16.md §3: quest 15058 came back
// every 30 min for the whole run (A4 27 «next» + 56 «gone for long», A5 34 + 37; 694 and 993 min near its goal, never
// done), as did 10261, 154, 15054, 15016 and 15042: the fixed 30 min of orderSkip let any change of level or journal
// (every other quest done or failed) put it back. Now each skip with no step of THAT quest parks it longer:
// 30 min, 2 h, 6 h, then 24 h. Only a real step of it (auto_attack.cpp: the objective changed, where its entry is
// erased) starts over; a change of level or of the journal's counts never does, and never shortens the park.
#pragma once

#include <cstdint>

namespace OrderPark
{
    inline constexpr uint32_t kMinMs = 60000u;
    inline constexpr uint32_t kHourMs = 3600000u;
    inline constexpr int kMaxFruitless = 1000;   // the count stops here: no overflow, the park stays 24 h

    struct State
    {
        uint32_t until = 0;    // tick count, ms; 0 = not parked (a wrap onto 0 is stored as 1)
        int fruitless = 0;     // skips in a row with no step of this quest done
    };

    // The park after the `fruitless`-th skip in a row (1 = the first).
    inline constexpr uint32_t parkMs(int fruitless)
    {
        if (fruitless <= 1)
        {
            return 30u * kMinMs;
        }
        if (fruitless == 2)
        {
            return 2u * kHourMs;
        }
        if (fruitless == 3)
        {
            return 6u * kHourMs;
        }
        return 24u * kHourMs;
    }

    // A skip with no step done: one more in a row, parked for parkMs of it.
    inline void onSkip(State& s, uint32_t now)
    {
        if (s.fruitless < kMaxFruitless)
        {
            ++s.fruitless;
        }
        s.until = now + parkMs(s.fruitless);
        if (s.until == 0)
        {
            s.until = 1;
        }
    }

    // A real step of this quest: its skips in a row are over.
    inline void onStep(State& s)
    {
        s.until = 0;
        s.fruitless = 0;
    }

    // True while the park lasts. Differences are taken signed, so a tick-count wrap is harmless.
    inline bool parked(const State& s, uint32_t now)
    {
        return s.until != 0 && static_cast<int32_t>(now - s.until) < 0;
    }

    // True when `oldUntil` is a park still running that outlasts `proposed`: the shorter one must not replace it
    // (orderSkip's longer park, deadGoal's hours over OrderPark's, the 45 min cap's 2 h over a 6 h park).
    inline bool keepLonger(uint32_t oldUntil, uint32_t proposed, uint32_t now)
    {
        return oldUntil != 0 && static_cast<int32_t>(now - oldUntil) < 0 &&
               static_cast<int32_t>(oldUntil - proposed) > 0;
    }

    inline constexpr uint32_t kCapParkMs = 7200000u;   // the 45 min cap's park: 2 h, or 3 other quests done
    inline constexpr int kCapQuests = 3;

    // The 45 min cap put a quest aside (after orderSkip ran): its 2 h and «back after 3 other quests done», but only
    // when that is the longer park; a park of 2 h or more already there (OrderPark's 6 h and 24 h, deadGoal's hours)
    // stays as it is, with its own untilDone. Returns true when the cap's park was applied.
    inline bool capPark(uint32_t& until, int& untilDone, uint32_t now, int questsDone)
    {
        uint32_t capUntil = now + kCapParkMs;
        capUntil = capUntil ? capUntil : 1u;
        if (until == 0 || static_cast<int32_t>(capUntil - until) >= 0)
        {
            until = capUntil;
            untilDone = questsDone + kCapQuests;
            return true;
        }
        return false;
    }

    // What is kept beside the exe: the ms left (0 = none), and the way back into `until` on the next run.
    inline uint32_t leftMs(const State& s, uint32_t now)
    {
        return parked(s, now) ? s.until - now : 0u;
    }
    inline uint32_t untilFromLeft(uint32_t left, uint32_t now)
    {
        if (left == 0)
        {
            return 0;
        }
        const uint32_t until = now + left;
        return until ? until : 1u;
    }
} // namespace OrderPark

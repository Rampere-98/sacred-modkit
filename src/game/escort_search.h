#pragma once
// EscortSearch: the clock of «the escorted one is not with the hero: looked for first» (escortFetch, auto_attack.cpp).
// Only std; unit-tested in CI (tests/escort_search_test.cpp). A5 16->18-12, quest 202 (Jacob, level 4, hero level 36): 24
// timeouts «not found in 15 min» and 42 visits, 3.7 h, because the 15 min ran on the wall clock from the first call: the
// hero spent them at merchants and detours (16 of the 24 windows stayed over 190 tiles from the place), and a clock never
// reset made a visit hours later time out at once (docs/Atascos-2026-12-16.md §10).
#include <cstdint>

namespace EscortSearch
{
    struct State
    {
        uint32_t lastTick = 0;
        uint32_t firstTick = 0;     // the search's first step (wall backstop)
        uint32_t activeMs = 0;      // time the escort was the goal gone for
        uint32_t nearMs = 0;        // of it, within kNearTiles of a place where the escorted one is looked for
    };

    inline constexpr uint32_t kGapMs = 5000;         // a longer gap between steps is another goal's time: not counted
    inline constexpr uint32_t kNearGiveUpMs = 180000; // 3 min at the place and no sign of him: not there
    inline constexpr uint32_t kActiveGiveUpMs = 1800000; // or 30 min of walking for him
    inline constexpr uint32_t kWallGiveUpMs = 3u * 3600u * 1000u; // or 3 h of wall clock, whatever the steps' spacing

    enum class Verdict
    {
        Keep,
        GiveUp
    };

    // One step of the search at `now`; `nearAPlace`: the hero is within kNearTiles of a place he is looked for at.
    inline Verdict step(State& s, uint32_t now, bool nearAPlace)
    {
        if (!s.firstTick)
        {
            s.firstTick = now ? now : 1;
        }
        const uint32_t dt = s.lastTick ? now - s.lastTick : 0;
        s.lastTick = now;
        if (dt > kGapMs)
        {
            if (now - s.firstTick >= kWallGiveUpMs)
            {
                s = State{};
                return Verdict::GiveUp;
            }
            return Verdict::Keep;
        }
        s.activeMs += dt;
        if (nearAPlace)
        {
            s.nearMs += dt;
        }
        if (s.nearMs >= kNearGiveUpMs || s.activeMs >= kActiveGiveUpMs || now - s.firstTick >= kWallGiveUpMs)
        {
            s = State{};
            return Verdict::GiveUp;
        }
        return Verdict::Keep;
    }

    // He was seen (with the hero again): the clock starts anew.
    inline void found(State& s)
    {
        s = State{};
    }
} // namespace EscortSearch

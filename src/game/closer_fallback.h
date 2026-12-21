// CloserFallback: when the journal's compass leads to a place with no creature and no sign twice, try the creature the
// quest is closed with, if the game's data name it (only std; unit-tested in CI: tests/closer_fallback_test.cpp).
// Case: main 31 (dark elf) — the compass says Silver Creek (3217,2771), the closing creature (Treville) stands at
// 2654,3051, 570 tiles away; 21 trips to the compass, none to him. Data: quest_closers.inc (closers_gen.py).
#pragma once

#include <cmath>
#include <cstdint>

namespace CloserFallback
{
    inline constexpr int kEmptyArrivals = 2;        // arrivals at the compass goal with nothing there before the fallback
    inline constexpr double kMinApartTiles = 40.0;  // a closer nearer than this to the compass goal is the same place
    inline constexpr int kMaxClosers = 31;          // the tried set is a 32-bit mask

    struct Closer
    {
        int32_t x, y;                               // tile
    };

    struct State
    {
        int empty = 0;                              // arrivals at the compass goal with nothing there
        uint32_t tried = 0;                         // bit i: closer i visited with nothing there either
    };

    inline void onEmptyArrival(State& s)
    {
        if (s.empty < 1000)
        {
            ++s.empty;
        }
    }

    // A visit to closer `index` ended with nothing there (arrival and a quiet minute, or the 6 min rule).
    inline void onVisited(State& s, int index)
    {
        if (index >= 0 && index < kMaxClosers)
        {
            s.tried |= 1u << index;
        }
    }

    // The closer to go to now: -1 while the compass is still to be trusted (fewer than kEmptyArrivals empty arrivals),
    // or when none is left (all tried, or all within kMinApartTiles of the compass goal); else the nearest untried to
    // the hero. Positions in tiles.
    inline int pick(const State& s, double compassX, double compassY, const Closer* closers, int n, double heroX,
                    double heroY)
    {
        if (s.empty < kEmptyArrivals || !closers)
        {
            return -1;
        }
        int best = -1;
        double bestDist = 0.0;
        for (int i = 0; i < n && i < kMaxClosers; ++i)
        {
            if (s.tried & (1u << i))
            {
                continue;
            }
            if (std::hypot(closers[i].x - compassX, closers[i].y - compassY) < kMinApartTiles)
            {
                continue;
            }
            const double d = std::hypot(closers[i].x - heroX, closers[i].y - heroY);
            if (best < 0 || d < bestDist)
            {
                best = i;
                bestDist = d;
            }
        }
        return best;
    }
} // namespace CloserFallback

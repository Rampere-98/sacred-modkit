#pragma once

// OrderClock: how long a quest goal has been gone for with nothing gained (AutoAttack::orderFollowTick). The time on
// the way to it does not count while the hero gets nearer within the visit under way; what stalls is kept across the
// visits. Before, «nearer» was measured against the nearest the hero had ever been, in any visit: a visit begun from
// farther off never got nearer than that and only ran the clock (A5, 22-12 09:18: quest 15021 skipped «gone for 20
// min, no step done nor nearer» 586 tiles from the goal after setting out 2582 tiles off, the best of an earlier
// visit about 113). Pure code, only std; tests in tests/order_clock_test.cpp.
#include <cstdint>

namespace OrderClock
{
    constexpr uint32_t kVisitGapMs = 30u * 1000u;   // not gone for this long: another visit begins
    constexpr double kNearerTiles = 10.0;           // this much nearer within the visit: its time so far was the way
    constexpr double kAtGoalTiles = 15.0;           // within this of the goal no time counts (killing, waiting there)

    struct Stall
    {
        uint32_t spent = 0;     // stalled time of the visits before
        uint32_t pending = 0;   // time of this visit since it last got nearer
        double visit = 0.0;     // the nearest in this visit, tiles
    };

    // A step done, or nearer than ever: all of it starts anew.
    inline void reset(Stall& s, double distanceTiles)
    {
        s.spent = 0;
        s.pending = 0;
        s.visit = distanceTiles;
    }

    // gapMs since the last tick of this goal. Returns the stalled time so far.
    inline uint32_t tick(Stall& s, uint32_t gapMs, double distanceTiles)
    {
        if (gapMs >= kVisitGapMs)
        {
            s.spent += s.pending;
            s.pending = 0;
            s.visit = distanceTiles;
        }
        else if (distanceTiles > kAtGoalTiles)
        {
            s.pending += gapMs;
        }
        if (distanceTiles < s.visit - kNearerTiles)
        {
            s.visit = distanceTiles;
            s.pending = 0;
        }
        return s.spent + s.pending;
    }
}

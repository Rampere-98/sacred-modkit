#pragma once

// OrderClock: how long a quest goal has been gone for with nothing gained (AutoAttack::orderFollowTick). The time on
// the way to it does not count while the hero gets nearer within the visit under way; what stalls is kept across the
// visits. Before, «nearer» was measured against the nearest the hero had ever been, in any visit: a visit begun from
// farther off never got nearer than that and only ran the clock (A5, 22-12 09:18: quest 15021 skipped «gone for 20
// min, no step done nor nearer» 586 tiles from the goal after setting out 2582 tiles off, the best of an earlier
// visit about 113). A way that is lost again (the next visit begins farther off than the last one got) was nothing
// gained: its time counts then, so getting near and being thrown back over and over still ends (review 23-12).
// Pure code, only std; tests in tests/order_clock_test.cpp.
#include <cstdint>

namespace OrderClock
{
    constexpr uint32_t kVisitGapMs = 30u * 1000u;   // not gone for this long: another visit begins
    constexpr double kNearerTiles = 10.0;           // this much nearer within the visit: its time so far was the way
    constexpr double kAtGoalTiles = 15.0;           // within this of the goal no time counts (killing, waiting there)
    constexpr double kJumpTiles = 60.0;             // this much farther in one tick: a jump (portal, stairs, a load)

    struct Stall
    {
        uint32_t spent = 0;     // stalled time of the visits before
        uint32_t pending = 0;   // time of this visit since it last got nearer
        uint32_t way = 0;       // time of this visit taken as the way so far
        double visit = 0.0;     // the nearest in this visit, tiles
        double start = 0.0;     // where this visit began, tiles
        double prev = 0.0;      // the distance at the tick before, tiles
    };

    // A step done, or nearer than ever: all of it starts anew.
    inline void reset(Stall& s, double distanceTiles)
    {
        s.spent = 0;
        s.pending = 0;
        s.way = 0;
        s.visit = distanceTiles;
        s.start = distanceTiles;
        s.prev = distanceTiles;
    }

    // gapMs since the last tick of this goal. Returns the stalled time so far.
    inline uint32_t tick(Stall& s, uint32_t gapMs, double distanceTiles)
    {
        // Another visit: after a gap, or a jump that leaves the hero farther off at once (the way back from there is
        // a way too, not a stall).
        if (gapMs >= kVisitGapMs || distanceTiles - s.prev > kJumpTiles)
        {
            s.spent += s.pending;
            // What the last visit got nearer and is lost again gained nothing: that share of its way counts (all of
            // it when the hero is back where the visit began or farther; a few tiles lost after a long way, little).
            if (distanceTiles > s.visit && s.start > s.visit)
            {
                const double lost = (distanceTiles - s.visit) / (s.start - s.visit);
                s.spent += lost >= 1.0 ? s.way : static_cast<uint32_t>(s.way * lost);
            }
            s.pending = 0;
            s.way = 0;
            s.visit = distanceTiles;
            s.start = distanceTiles;
        }
        else if (distanceTiles > kAtGoalTiles)
        {
            s.pending += gapMs;
        }
        if (distanceTiles < s.visit - kNearerTiles)
        {
            s.visit = distanceTiles;
            s.way += s.pending;
            s.pending = 0;
        }
        s.prev = distanceTiles;
        return s.spent + s.pending;
    }
}

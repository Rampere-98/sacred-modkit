#pragma once
// The pure decision for a goal with no route-net node near it that the agent's own map does not reach (no globals, no
// logging, no files, std only: tests/no_node_goal_test.cpp, CI job "unit-tests"). docs/Atascos-2026-12-21 (the study's
// islands check): the givers of quests 10252, 15079 and 15082 lie on a land mass the hero cannot walk to (212 tiles of
// water between, no node of the net, no door, none of the hero's portals leads there), yet each was tried 23-26 times,
// 2-3 h in all, the «no way found» block rising to 2 h and the goal coming back through the book. Once the net has no node
// within kReach tiles of it, the agent's map knows no ground within kReach and the travel gave up on it three times, it
// is parked 1 h, 6 h, then 24 h (review 59b680dc P5: the first park is short, a goal on unexplored land may be a false
// positive); it is let go sooner when the hero joins a portal it had not, or its map gains ground near.
// Time is a 32-bit millisecond tick that may wrap: differences are taken signed.
#include <cstdint>

namespace NoNodeGoal
{
    inline constexpr int kReach = 120;     // as RouteNet's kReach: a node this near an end is tried for it (tiles)
    inline constexpr int kMinLocks = 3;    // «no way found» blocks of the tile before it is parked
    inline constexpr uint32_t kParkMinutes[3] = {60, 360, 1440};   // a first wrong park costs an hour, not six

    struct Evidence
    {
        bool netRead = false;        // the route net is loaded and holds nodes on the goal's layer
        int nodeGap = -1;            // tiles (the larger axis) to the nearest node on that layer, -1 unknown
        bool mapKnownNear = false;   // the agent's map holds walkable ground within kReach of the goal
        int locks = 0;               // times the «no way found» block fired for this tile
        uint32_t portals = 0;        // the hero's joined-portals mask
    };

    struct State
    {
        int parks = 0;               // times parked so far (the next park is longer)
        uint32_t until = 0;          // tick when the park ends
        uint32_t portalsAtPark = 0;  // the mask when it was parked
        bool parked = false;
    };

    struct Verdict
    {
        bool park = false;
        uint32_t minutes = 0;
    };

    inline bool unreachable(const Evidence& e)
    {
        return e.netRead && e.nodeGap > kReach && !e.mapKnownNear && e.locks >= kMinLocks;
    }

    // Park only when unreachable and not parked already.
    inline Verdict decide(const Evidence& e, const State& s)
    {
        Verdict v;
        if (s.parked || !unreachable(e))
        {
            return v;
        }
        v.park = true;
        v.minutes = kParkMinutes[s.parks < 3 ? s.parks : 2];
        return v;
    }

    inline void apply(State& s, const Verdict& v, uint32_t now, uint32_t portals)
    {
        if (!v.park)
        {
            return;
        }
        s.parked = true;
        ++s.parks;
        s.until = now + v.minutes * 60000u;
        s.portalsAtPark = portals;
    }

    // True when the park should end: its time ran out, the hero joined a portal it had not, or the agent's map gained
    // ground near the goal.
    inline bool lifted(const State& s, const Evidence& e, uint32_t now)
    {
        if (!s.parked)
        {
            return false;
        }
        if (static_cast<int32_t>(now - s.until) >= 0)
        {
            return true;
        }
        return (e.portals & ~s.portalsAtPark) != 0 || e.mapKnownNear;
    }

    // True when a block that ends at `blockUntil`, put on the tile later, must not replace the park (it would cut it
    // short: review 59b680dc P4). A block as long or longer may.
    inline bool keepsPark(const State& s, uint32_t blockUntil)
    {
        return s.parked && static_cast<int32_t>(s.until - blockUntil) > 0;
    }

    // The park is over (after lifted() said so): the goal may be tried again, the next park is longer.
    inline void release(State& s)
    {
        s.parked = false;
    }
} // namespace NoNodeGoal

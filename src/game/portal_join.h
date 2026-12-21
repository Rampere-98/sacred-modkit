// PortalJoin: when to go out of one's way to join a surface portal, and when to give the trip up (only std; unit-tested
// in CI: tests/portal_join_test.cpp). Wired in AutoAttack::portalLeg (auto_attack.cpp).
// Why: portals 10 (3291,1397, Eastern Moors) and 11 (4062,2508, Mage Enclave) serve the whole east of the map (38
// quest places, x 3500-4330, y 1480-2670: 2001-2303 and 15062-15077): from them 9-889 tiles; from the best joined
// portal (7) 1650-3180. No copy has them (hero's portals 2bf: 0-5, 7, 9). The «on the way» rule (<= 60 tiles more as the
// crow flies) never arms them: from the hub the detour is 455 tiles.
#pragma once

#include <cstdint>

namespace PortalJoin
{
    // --- 1. The trip is kept near the portal (the A4 case: 133 tiles more, portal 6, dropped 80 tiles from it).
    inline constexpr double kDropExtraTiles = 90.0;     // detour that may drop a trip armed «on the way»
    inline constexpr double kCommitTiles = 80.0;        // within this of the portal, the trip is finished
    inline constexpr uint32_t kOffWayMs = 15000;        // how long the detour must stay too big

    struct Look
    {
        double extraTiles = 0.0;        // hero -> portal -> goal minus hero -> goal (crow)
        double heroToPortal = 0.0;      // tiles
        uint32_t offWayForMs = 0;       // how long extraTiles has been over kDropExtraTiles
        bool dedicated = false;         // the trip was armed by wantsTrip: the goal is not the reason
    };

    inline bool drop(const Look& l)
    {
        if (l.dedicated || l.heroToPortal <= kCommitTiles)
        {
            return false;
        }
        return l.extraTiles > kDropExtraTiles && l.offWayForMs > kOffWayMs;
    }

    // --- 2. A trip made to join the portal on purpose.
    inline constexpr int kMinGoals = 3;                 // open quest places that gain from the portal
    inline constexpr double kMinSavingTiles = 300.0;    // what one place gains: way by the joined portals - way by it
    inline constexpr double kShare = 0.6;               // ... and its way by the new portal at most this of the old
    inline constexpr double kPays = 2.0;                // the gains must pay the walk to join it this many times
    inline constexpr double kMaxWalkTiles = 3500.0;     // no walk to join it longer than this

    struct Goal
    {
        double viaJoined = 0.0;     // tiles from the best joined portal (or the hero) to the place, by the net/map
        double viaPortal = 0.0;     // tiles from the candidate portal to the place
    };

    // The places that gain enough from the portal and what they gain in all (tiles); for wantsTrip and the log.
    struct Tally
    {
        int count = 0;
        double saved = 0.0;
    };

    inline Tally tally(const Goal* goals, int n)
    {
        Tally t;
        if (!goals)
        {
            return t;
        }
        for (int i = 0; i < n; ++i)
        {
            const double gain = goals[i].viaJoined - goals[i].viaPortal;
            if (gain >= kMinSavingTiles && goals[i].viaPortal <= kShare * goals[i].viaJoined)
            {
                ++t.count;
                t.saved += gain;
            }
        }
        return t;
    }

    // `walkToPortal`: tiles on foot from the hero (or from his nearest joined portal) to the candidate.
    // True: go and join it now (the caller checks: no deadline running, no fight, the hero in the level band of the
    // goals, the portal not tried twice, the way there known).
    inline bool wantsTrip(double walkToPortal, const Goal* goals, int n)
    {
        if (!goals || n <= 0 || walkToPortal <= 0.0 || walkToPortal > kMaxWalkTiles)
        {
            return false;
        }
        const Tally t = tally(goals, n);
        return t.count >= kMinGoals && t.saved >= kPays * walkToPortal;
    }
} // namespace PortalJoin

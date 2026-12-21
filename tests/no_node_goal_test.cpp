// Tests for NoNodeGoal (src/game/no_node_goal.h), the pure core of parking a goal with no route-net node near it.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/no_node_goal_test.cpp -o no_node_goal_test && ./no_node_goal_test
// The numbers come from the givers of quests 10252 (2080,903), 15079 and 15082: nearest node 667, 1265 and 794 tiles off.
#include "no_node_goal.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

using namespace NoNodeGoal;

static int g_failed = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

static constexpr uint32_t kMinMs = 60000u;

// A giver across the water: net read, 667 tiles from the nearest node, no map near, blocked three times, the hero's portals 0x2bf.
static Evidence farGoal()
{
    Evidence e;
    e.netRead = true;
    e.nodeGap = 667;
    e.mapKnownNear = false;
    e.locks = 3;
    e.portals = 0x2bf;
    return e;
}

int main()
{
    // 1. Unreachable needs the net read, a gap over kReach, no map near and three locks, each on its own.
    {
        CHECK(unreachable(farGoal()));
        Evidence e = farGoal();
        e.netRead = false;
        CHECK(!unreachable(e));
        e = farGoal();
        e.nodeGap = kReach;
        CHECK(!unreachable(e));
        e.nodeGap = kReach + 1;
        CHECK(unreachable(e));
        e = farGoal();
        e.mapKnownNear = true;
        CHECK(!unreachable(e));
        e = farGoal();
        e.locks = kMinLocks - 1;
        CHECK(!unreachable(e));
        e = farGoal();
        e.nodeGap = -1;
        CHECK(!unreachable(e));
    }
    // 2. The park grows 1 h, 6 h, 24 h and stays there; never parked twice at once.
    {
        State s;
        uint32_t now = 1000;
        const uint32_t want[] = {60, 360, 1440, 1440, 1440};
        for (int i = 0; i < 5; ++i)
        {
            const Verdict v = decide(farGoal(), s);
            CHECK(v.park);
            CHECK(v.minutes == want[i]);
            apply(s, v, now, 0x2bf);
            CHECK(s.parked && s.parks == i + 1);
            CHECK(s.until == now + want[i] * kMinMs);
            CHECK(!decide(farGoal(), s).park);   // already parked
            now = s.until + 1;                   // its time runs out
            CHECK(lifted(s, farGoal(), now));
            release(s);
            CHECK(!s.parked);
        }
    }
    // 3. Nothing parks when the evidence says reachable; apply with no verdict changes nothing.
    {
        State s;
        Evidence e = farGoal();
        e.locks = 2;
        const Verdict v = decide(e, s);
        CHECK(!v.park && v.minutes == 0);
        apply(s, v, 5, 0);
        CHECK(!s.parked && s.parks == 0 && s.until == 0);
    }
    // 4. Lifted early by a portal joined since, or by the map gaining ground; not by the same portals.
    {
        State s;
        apply(s, decide(farGoal(), s), 5000, 0x2bf);
        Evidence e = farGoal();
        CHECK(!lifted(s, e, 6000));
        e.portals = 0x2bf | (1u << 14);
        CHECK(lifted(s, e, 6000));
        e = farGoal();
        e.portals = 0x2b7;                       // fewer portals: no new bit
        CHECK(!lifted(s, e, 6000));
        e = farGoal();
        e.mapKnownNear = true;
        CHECK(lifted(s, e, 6000));
    }
    // 5. A park across the tick count's wrap holds, and ends on time.
    {
        State s;
        const uint32_t now = 0xFFFFF000u;
        apply(s, decide(farGoal(), s), now, 0x2bf);   // until wraps to a small number
        CHECK(s.until < now);
        CHECK(!lifted(s, farGoal(), now + 10));
        CHECK(!lifted(s, farGoal(), s.until - 1));
        CHECK(lifted(s, farGoal(), s.until));
    }
    // 6. Not parked: never lifted.
    {
        State s;
        Evidence e = farGoal();
        e.mapKnownNear = true;
        e.portals = 0xFFFFFFFFu;
        CHECK(!lifted(s, e, 1));
    }

    // 7. A later, shorter block does not cut a park short; an equal or longer one may; not parked: any block goes.
    {
        State s;
        CHECK(!keepsPark(s, 100));
        apply(s, decide(farGoal(), s), 5000, 0x2bf);   // 1 h
        CHECK(keepsPark(s, 5000 + 10 * kMinMs));
        CHECK(keepsPark(s, s.until - 1));
        CHECK(!keepsPark(s, s.until));
        CHECK(!keepsPark(s, s.until + 1));
        release(s);
        CHECK(!keepsPark(s, 5000 + 10 * kMinMs));
        // across the tick count's wrap
        State w;
        apply(w, decide(farGoal(), w), 0xFFFFF000u, 0);
        CHECK(keepsPark(w, 0xFFFFF000u + 30 * kMinMs));
        CHECK(!keepsPark(w, w.until + 5));
    }

    // 8. The far-approach kind (15022: three tries, the closest 26-38 tiles off, the net has nodes near): parked by
    // approach, lifted by a new portal or another region, not by the map; never when it got within 25 tiles.
    {
        Evidence e;
        e.netRead = true;
        e.nodeGap = 10;            // the net reaches near it: not the first kind
        e.mapKnownNear = true;
        e.locks = 3;
        e.portals = 0x2bf;
        e.region = 44;
        e.approach = 26;
        CHECK(!unreachable(e) && farApproach(e));
        State s;
        const Verdict v = decide(e, s);
        CHECK(v.park && v.byApproach && v.minutes == 60);
        apply(s, v, 1000, e.portals, e.region);
        CHECK(s.parked && s.byApproach && s.regionAtPark == 44);
        CHECK(!decide(e, s).park);
        CHECK(!lifted(s, e, 2000));                       // the map near the goal does not lift it
        Evidence same = e;
        same.region = 44;
        CHECK(!lifted(s, same, 2000));
        Evidence other = e;
        other.region = 7;
        CHECK(lifted(s, other, 2000));                    // the hero is in another region
        Evidence portal = e;
        portal.portals |= 1u << 14;
        CHECK(lifted(s, portal, 2000));                   // a portal it had not
        Evidence unknown = e;
        unknown.region = -1;
        CHECK(!lifted(s, unknown, 2000));                 // an unknown region says nothing
        CHECK(lifted(s, e, s.until));                     // its time is over
        Evidence closeIn = e;
        closeIn.approach = kFarApproach;
        CHECK(!farApproach(closeIn) && !decide(closeIn, State{}).park);
        Evidence two = e;
        two.locks = 2;
        CHECK(!farApproach(two));
        Evidence unk = e;
        unk.approach = -1;
        CHECK(!farApproach(unk));
        // Both kinds at once is the net's kind (lifted by the map as before).
        Evidence both = farGoal();
        both.approach = 300;
        State t;
        CHECK(!decide(both, t).byApproach);
    }

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("no_node_goal_test: all passed\n");
    return EXIT_SUCCESS;
}

// Tests for HorseJam (src/game/horse_jam.h): when the "20 s in one place on horseback" rule gets the hero off the horse.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/horse_jam_test.cpp -o horse_jam_test && ./horse_jam_test
// Cases from docs/propuestas/horse_jam-analisis.md (A4 87 and A5 92 of these events, 17-18 Dec 2026).
#include "horse_jam.h"

#include <cstdint>
#include <cstdio>

using namespace HorseJam;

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

constexpr uint32_t S = 1000;
constexpr uint32_t NO_FIGHT = 600 * S;

static Facts facts(uint32_t stuck, uint32_t mounted, bool walking = true, uint32_t sinceFight = NO_FIGHT, uint32_t failed = 0)
{
    return Facts{stuck, mounted, walking, sinceFight, failed, false};
}

int main()
{
    // 1. The rule as it was: 20 s still, 20 s in the saddle, a walk going nowhere, the jam begun in the saddle.
    {
        CHECK(decide(facts(20 * S, 20 * S)) == Action::Dismount);
        CHECK(decide(facts(24 * S, 20 * S)) == Action::Dismount);           // the jam 4 s older than the saddle: same
        CHECK(decide(facts(19 * S, 30 * S)) == Action::Stay);               // not 20 s still yet
        CHECK(decide(facts(30 * S, 19 * S)) == Action::Stay);               // not 20 s in the saddle yet
        CHECK(decide(facts(30 * S, 0)) == Action::Stay);                    // on foot
        CHECK(decide(facts(30 * S, 30 * S, false)) == Action::Stay);        // no walk: looking around a goal
    }

    // 2. A jam older than the saddle is not the horse's (A5 07:20:32: still since 07:19:44, mounted at 07:20:12).
    {
        CHECK(decide(facts(48 * S, 20 * S)) == Action::Stay);
        CHECK(decide(facts(25 * S + 1, 20 * S)) == Action::Stay);           // 5.001 s older than the saddle
        CHECK(decide(facts(25 * S, 20 * S)) == Action::Dismount);           // exactly 5 s: still the saddle's
    }

    // 3. A fight within 15 s: the hero stands to fight, it is not a jam (27 of the 179 had one in the 20 s before).
    {
        CHECK(decide(facts(20 * S, 20 * S, true, 5 * S)) == Action::Stay);
        CHECK(decide(facts(20 * S, 20 * S, true, 15 * S)) == Action::Dismount);
    }

    // 4. A spot where a dismount did not free the hero: no dismount there again (A4 2760,1500: 10 events).
    {
        CHECK(decide(facts(20 * S, 20 * S, true, NO_FIGHT, 1)) == Action::Stay);
        CHECK(decide(facts(20 * S, 20 * S, true, NO_FIGHT, 3)) == Action::Stay);
    }

    // 5. Judging the dismount: freed with a move of more than 6 tiles, not freed after 20 s without one.
    {
        CHECK(judge(0, 5 * S) == Outcome::Pending);
        CHECK(judge(6, 19 * S) == Outcome::Pending);
        CHECK(judge(7, 3 * S) == Outcome::Freed);
        CHECK(judge(40, 60 * S) == Outcome::Freed);                         // it got going, late
        CHECK(judge(6, 20 * S) == Outcome::NotFreed);
        CHECK(judge(2, 45 * S) == Outcome::NotFreed);
    }

    // 5b. A hostile within 8 tiles (A5 01:27:49: off the horse with one at 2 tiles, the last blow 15 s old): stay in the
    //     saddle, whatever else holds; without one the same facts dismount.
    {
        Facts f = facts(20 * S, 20 * S);
        CHECK(decide(f) == Action::Dismount);
        f.foeNear = true;
        CHECK(decide(f) == Action::Stay);
        CHECK(kFoeNearTiles == 8.0);
    }

    // 6. Only a dismount that freed the hero costs the 5 min on foot (before: 5 min every time).
    {
        CHECK(footMs(Outcome::Freed) == 5u * 60u * S);
        CHECK(footMs(Outcome::NotFreed) == 0u);
        CHECK(footMs(Outcome::Pending) == 0u);
    }

    // 7. Five visits to one spot (the log: 120 of 179 dismounts freed nothing): the first dismount shows it, the rest stay.
    {
        int dismounts = 0, stays = 0;
        uint32_t failedAtSpot = 0;
        const bool freed[] = {false, false, true, false, false};            // five visits to one spot
        for (bool wasFreed : freed)
        {
            if (decide(facts(20 * S, 20 * S, true, NO_FIGHT, failedAtSpot)) == Action::Dismount)
            {
                ++dismounts;
                if (!wasFreed)
                {
                    ++failedAtSpot;
                }
            }
            else
            {
                ++stays;
            }
        }
        CHECK(dismounts == 1);                                              // the first one only: it did not free it
        CHECK(stays == 4);
    }

    if (g_failed)
    {
        std::printf("horse_jam_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("horse_jam_test: all passed\n");
    return 0;
}

// Tests for StuckReload (src/game/stuck_reload.h): load, load earlier, hold or close when the hero is stuck 5 min.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/stuck_reload_test.cpp -o stuck_reload_test && ./stuck_reload_test
// Cases from docs/propuestas/stuck_reload-analisis.md (the 18 "5 min in one place" reloads of A4 and A5, 2026-12-17/18).
#include "stuck_reload.h"

#include <cstdint>
#include <cstdio>
#include <string>

using namespace StuckReload;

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
constexpr uint32_t MIN = 60 * S;

static Facts facts(uint32_t stuckMs, uint32_t sinceSaveMs, uint32_t reloadsHere, bool legit = false, bool starved = false)
{
    return Facts{stuckMs, sinceSaveMs, reloadsHere, legit, starved};
}

int main()
{
    // 1. Under 5 min nothing is done, whatever else is true.
    {
        CHECK(decide(facts(299 * S, 10 * S, 0)) == Verdict::Wait);
        CHECK(decide(facts(0, kNever, 0)) == Verdict::Wait);
        CHECK(decide(facts(299 * S, 10 * S, 5, false, true)) == Verdict::Wait);   // starved too: not before 5 min
    }

    // 2. At 5 min with a save from before the jam and no earlier loads here: the last save, as today.
    {
        CHECK(decide(facts(5 * MIN, 400 * S, 0)) == Verdict::Reload);
        CHECK(decide(facts(5 * MIN, kNever, 0)) == Verdict::Reload);   // no save in this process (after a restart)
        CHECK(decide(facts(5 * MIN, 5 * MIN, 0)) == Verdict::Reload);  // saved exactly when the jam began: not in it
    }

    // 3. A save made after the jam began holds the jam: the one before it (A4 07:38:43, 79 s before the reload).
    {
        CHECK(saveInJam(facts(5 * MIN, 79 * S, 0)));
        CHECK(decide(facts(5 * MIN, 79 * S, 0)) == Verdict::ReloadEarlier);
        CHECK(decide(facts(5 * MIN, 5 * MIN - 1, 1)) == Verdict::ReloadEarlier);
        CHECK(!saveInJam(facts(5 * MIN, kNever, 0)));
    }

    // 4. A talk, a trade or a fight is the game's wait, up to 10 min; then it is a jam.
    {
        CHECK(decide(facts(5 * MIN, 400 * S, 0, true)) == Verdict::Wait);
        CHECK(decide(facts(10 * MIN - 1, 79 * S, 0, true)) == Verdict::Wait);
        CHECK(decide(facts(10 * MIN, 79 * S, 0, true)) == Verdict::ReloadEarlier);
        CHECK(decide(facts(10 * MIN, 700 * S, 0, true)) == Verdict::Reload);
    }

    // 5. Starved (the address space spent, bad_alloc): never a load in place, the process is closed to start again.
    {
        CHECK(decide(facts(5 * MIN, 400 * S, 0, false, true)) == Verdict::CloseToRestart);
        CHECK(decide(facts(5 * MIN, 79 * S, 3, true, true)) == Verdict::CloseToRestart);
    }

    // 6. The spot has cost two loads already: no load, the goal is parked; 20 min on, the save before it.
    {
        CHECK(decide(facts(5 * MIN, 400 * S, 2)) == Verdict::Hold);
        CHECK(decide(facts(19 * MIN, 400 * S, 3)) == Verdict::Hold);
        CHECK(decide(facts(20 * MIN, 400 * S, 2)) == Verdict::ReloadEarlier);
        CHECK(decide(facts(5 * MIN, 79 * S, 2)) == Verdict::Hold);   // even with a save in the jam: the spot is the cause
    }

    // 6b. A spot that cost four loads is not waited on again: the save before it at once (review S1).
    {
        CHECK(decide(facts(5 * MIN, 400 * S, 4)) == Verdict::ReloadEarlier);
        CHECK(decide(facts(5 * MIN, 400 * S, 2)) == Verdict::Hold);
        CHECK(decide(facts(25 * MIN, 400 * S, 3)) == Verdict::ReloadEarlier);
        CHECK(decide(facts(5 * MIN, 400 * S, 3)) == Verdict::Hold);
    }

    // 7. The 18 real reloads, with the facts as they were (stuck 300 s; seconds since the last save; reloads at the
    //    spot earlier in the process; starved only for the two before a crash).
    {
        struct Real
        {
            const char* id;
            uint32_t sinceSaveS;
            uint32_t here;
            bool starved;
            Verdict expect;
        };
        const Real real[] = {
            // A4, tile 2884,1462 unless noted
            {"A4 07:40", 79, 0, false, Verdict::ReloadEarlier},   // saved 3.7 min into the jam
            {"A4 07:45", 409, 1, false, Verdict::Reload},
            {"A4 07:51", 740, 2, false, Verdict::Hold},           // was the 3rd load of the same save
            {"A4 12:52", 218, 3, false, Verdict::Hold},
            {"A4 12:57", 548, 4, false, Verdict::ReloadEarlier},
            {"A4 13:03", 878, 5, false, Verdict::ReloadEarlier},
            {"A4 17:38", 513, 6, false, Verdict::ReloadEarlier},
            {"A4 18:52", 731, 7, false, Verdict::ReloadEarlier},
            {"A4 04:06", 383, 0, true, Verdict::CloseToRestart},  // 2990,2710: 5 s before the c0000005
            // A5
            {"A5 16:24", 299, 0, false, Verdict::ReloadEarlier},  // 2521,2117, saved 24 s after the talk, jam 24 s on
            {"A5 17:06", 271, 0, false, Verdict::ReloadEarlier},
            {"A5 17:12", 601, 1, false, Verdict::Reload},
            {"A5 17:17", 931, 2, false, Verdict::Hold},
            {"A5 18:31", 609, 3, false, Verdict::Hold},
            {"A5 08:17", 291, 4, false, Verdict::ReloadEarlier},
            {"A5 08:22", 621, 5, false, Verdict::ReloadEarlier},
            {"A5 08:28", 951, 6, false, Verdict::ReloadEarlier},
            {"A5 19:51", 623, 0, true, Verdict::CloseToRestart},  // 2762,1645: 20 bad_alloc in the minute before
        };
        int reloads = 0, earlier = 0, holds = 0, closes = 0;
        for (const Real& r : real)
        {
            const Verdict v = decide(facts(5 * MIN, r.sinceSaveS * S, r.here, false, r.starved));
            if (v != r.expect)
            {
                std::printf("FAIL %s: %s\n", r.id, name(v));
                ++g_failed;
            }
            reloads += v == Verdict::Reload;
            earlier += v == Verdict::ReloadEarlier;
            holds += v == Verdict::Hold;
            closes += v == Verdict::CloseToRestart;
        }
        // Before: 18 loads of the last save. Now: 2 of it, 10 of the save before it (3 at once, 7 from the fourth load
        // at one spot on), 4 held, 2 closes before a crash.
        CHECK(reloads == 2);
        CHECK(earlier == 10);
        CHECK(holds == 4);
        CHECK(closes == 2);
    }

    // 8. Names, for the log.
    {
        CHECK(std::string(name(Verdict::Wait)) == "wait");
        CHECK(std::string(name(Verdict::CloseToRestart)).find("close") == 0);
    }

    if (g_failed)
    {
        std::printf("stuck_reload_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("stuck_reload_test: all passed\n");
    return 0;
}

#pragma once

// HorseJam: the "20 s in one place on horseback: off the horse" rule of AutoAttack's watchStuck, judged. Pure decision
// code, only std, tests in tests/horse_jam_test.cpp; wiring in docs/propuestas/horse_jam-cableado.md.
//
// Why (docs/propuestas/horse_jam-analisis.md, A4 87 and A5 92 of these in 47 and 63 h, b681714a):
//  - The rule fired 1.9 times an hour per copy, every one a 20 s stand (29 min a copy) and then 5 min on foot (the next
//    horse came a median 10.6 min later).
//  - In 120 of 179 the hero was still jammed in the 60 s after it dismounted ("no nearer to tile .. in 20 s",
//    "stuck guard", "no way found"): the horse was not the cause. The jam is the place's (the route net, the same few
//    tiles come back: 2760,1500 · 1170,3060 · 3330,2430 · 3120,2220).
//  - Where the jam began before the hero mounted the horse cannot be the cause either (13 shown in the log).
// So: dismount only if the jam began in the saddle and this spot has not shown that the horse is not the cause; judge
// the dismount 20 s later, and only a dismount that freed the hero costs the 5 min on foot.
#include <cstdint>

namespace HorseJam
{
    constexpr uint32_t kStandMs = 20u * 1000u;        // still and mounted this long: the rule asks
    constexpr uint32_t kJamOlderMs = 5u * 1000u;      // a jam older than the saddle by more than this is not the horse's
    constexpr uint32_t kFightQuietMs = 15u * 1000u;   // a fight within this is no jam, the hero stands to fight
    constexpr uint32_t kJudgeAfterMs = 20u * 1000u;   // after a dismount, this long to see it free the hero
    constexpr int kFreedTiles = 6;                    // moved more than this from the dismount: freed (as watchStuck)
    constexpr uint32_t kFootMs = 5u * 60u * 1000u;    // on foot after a dismount that freed the hero
    constexpr double kFoeNearTiles = 8.0;             // a hostile nearer than this: no dismount (the last blow may be old)

    struct Facts
    {
        uint32_t stuckMs;       // ms without progress (watchStuck: now - s_since)
        uint32_t mountedMs;     // ms in the saddle (now - s_mountedSince), 0 on foot
        bool walking;           // ClickWalk::routing() || g_questTravel: a walk that goes nowhere
        uint32_t sinceFightMs;  // ms since the last fight (foughtWithin); a large value when none
        uint32_t failedHere;    // dismounts within 10 tiles of here that did not free the hero (this process)
        bool foeNear = false;   // a hostile within kFoeNearTiles: the horse stays under the hero (A5 01:27:49: off it with one at 2)
    };

    enum class Action : uint8_t { Stay, Dismount };

    inline Action decide(const Facts& f)
    {
        if (!f.walking || f.mountedMs == 0 || f.stuckMs < kStandMs || f.mountedMs < kStandMs)
        {
            return Action::Stay;
        }
        if (f.sinceFightMs < kFightQuietMs || f.foeNear)
        {
            return Action::Stay;
        }
        // The jam began before the saddle: the horse did not bring it (stuckMs counts from the jam's start).
        if (f.stuckMs > f.mountedMs + kJamOlderMs)
        {
            return Action::Stay;
        }
        // This spot has shown it: the hero dismounted here and was as stuck as before.
        return f.failedHere >= 1 ? Action::Stay : Action::Dismount;
    }

    enum class Outcome : uint8_t { Pending, Freed, NotFreed };

    // After a dismount: movedTiles is the largest distance (tiles) from the dismount spot since, sinceMs the time since.
    inline Outcome judge(int movedTiles, uint32_t sinceMs)
    {
        if (movedTiles > kFreedTiles)
        {
            return Outcome::Freed;
        }
        return sinceMs < kJudgeAfterMs ? Outcome::Pending : Outcome::NotFreed;
    }

    // How long the hero stays on foot (g_onFootUntil) for the verdict: only a dismount that freed it is worth it.
    inline uint32_t footMs(Outcome outcome)
    {
        return outcome == Outcome::Freed ? kFootMs : 0;
    }
}

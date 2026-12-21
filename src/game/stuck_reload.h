#pragma once

// StuckReload: what to do when the hero has made no progress for 5 minutes (AutoAttack's watchStuck): load the last
// save, load the one before it, hold, or close the process to start again. Pure decision code, only std, tests in
// tests/stuck_reload_test.cpp; wiring in docs/propuestas/stuck_reload-cableado.md.
//
// Why (docs/propuestas/stuck_reload-analisis.md, the 18 "5 min in one place" reloads of A4/A5, b681714a):
//  - 15 of 18 were the same jam, tile 2884,1462, the edge of the route net on the way to a far goal; 8 of those were
//    the 2nd or 3rd load of the same save (44 min spent loading a place that holds the hero), and 5 loads put the hero
//    back into a jam that its own save had been written in (the save came after the jam began).
//  - 2 of 18 (A4 04:06, A5 19:51) were the last thing before the crash: AutoAttack was throwing bad_alloc, the address
//    space was spent; a load in place is what killed both (MemGuard).
// Time is in ms; a wrap is not a concern here (the caller passes differences).
#include <cstdint>

namespace StuckReload
{
    enum class Verdict : uint8_t
    {
        Wait,           // not yet (or a wait that is the game's, not a jam)
        Reload,         // the last save, as today
        ReloadEarlier,  // the save before it (AgentSave::restoreBackup), then load: the last one holds the jam
        Hold,           // no load: the spot, not the save, is the problem; the goal is parked, the check repeats
        CloseToRestart  // no load in place: the map written, the process closed, the launcher starts it again
    };

    constexpr uint32_t kReloadAfterMs = 5u * 60u * 1000u;   // as today: 300 s with no progress
    constexpr uint32_t kLegitWaitMs = 10u * 60u * 1000u;    // a talk, a trade or a fight holds the reload up to here
    constexpr uint32_t kHoldMaxMs = 20u * 60u * 1000u;      // a Hold gives way to ReloadEarlier at 20 min
    constexpr uint32_t kSpotLimit = 2;                      // reloads at one spot before the spot is the suspect
    constexpr uint32_t kSpotCloseAfter = 4;                 // loads at one spot: no more holds, the save before it at once
    constexpr uint32_t kNever = 0xFFFFFFFFu;                // sinceSaveMs: no save made in this process

    struct Facts
    {
        uint32_t stuckMs;       // ms with no progress (watchStuck: now - s_since)
        uint32_t sinceSaveMs;   // ms since the last save asked for in this process, or kNever
        uint32_t reloadsHere;   // reloads for a jam within 20 tiles of this one, earlier in this process
        bool legitWait;         // talking or trading with an NPC, a dialog open, a fight under way: not the hero's fault
        bool starved;           // MemGuard::tooTightToLoad, or AutoAttack throwing bad_alloc: nothing can be loaded
    };

    // True when the last save was asked for after the jam began: loading it puts the hero back into the jam.
    inline bool saveInJam(const Facts& f)
    {
        return f.sinceSaveMs != kNever && f.sinceSaveMs < f.stuckMs;
    }

    inline Verdict decide(const Facts& f)
    {
        if (f.stuckMs < kReloadAfterMs)
        {
            return Verdict::Wait;
        }
        if (f.starved)
        {
            return Verdict::CloseToRestart;
        }
        if (f.legitWait && f.stuckMs < kLegitWaitMs)
        {
            return Verdict::Wait;
        }
        if (f.reloadsHere >= kSpotLimit)
        {
            // A hold buys the caller time to park the goal; a spot that cost four loads is not waited on again.
            if (f.reloadsHere >= kSpotCloseAfter)
            {
                return Verdict::ReloadEarlier;
            }
            return f.stuckMs < kHoldMaxMs ? Verdict::Hold : Verdict::ReloadEarlier;
        }
        return saveInJam(f) ? Verdict::ReloadEarlier : Verdict::Reload;
    }

    // For the log line.
    inline const char* name(Verdict v)
    {
        switch (v)
        {
        case Verdict::Wait: return "wait";
        case Verdict::Reload: return "reload the last save";
        case Verdict::ReloadEarlier: return "load the save before it";
        case Verdict::Hold: return "hold: no load, this spot has cost loads already";
        case Verdict::CloseToRestart: return "close to restart: no load in place";
        }
        return "?";
    }
}

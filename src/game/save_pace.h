#pragma once

// SavePace: how soon after the last save of any kind the agent may save again. Pure decision code, only std, so it
// can be tested without the game (tests/save_pace_test.cpp). Wired in agent_save.cpp (docs/propuestas/save_pace-cableado.md).
//
// Why: every game save freezes the presenting thread ~2.7-3.2 s (two freezes: ~1.4-2.5 s that grows with the save,
// then ~1.0 s fixed). A4/A5 (b681714a) saved 6.3-6.9 times an hour because the 10-minute timer counted from the last
// *periodic* save, not from the last save of any kind, so quest/visit/level saves were followed by another one a few
// minutes later (88 of 114 saves came <5 min after another). With a minimum gap of 90 s for a quest and 10 min for
// the rest, the same play gives ~5 saves an hour. A restart never waits: that save is the one before the process dies.
// The gaps are short because a death reloads the last save (agent_save.cpp load()): what waits here is lost with it.
//
// Time is a 32-bit millisecond tick (GetTickCount); differences are unsigned, so a wrap is harmless. "No save yet in
// this process" is kNever.
#include <cstdint>
#include <string>

namespace SavePace
{
    // Why a save is wanted. A bit mask, several can be pending at once (a quest done in a merchant's house is a quest
    // and a visit).
    enum Cause : uint8_t
    {
        Periodic = 1,   // 10 minutes played with experience gained
        Quest = 2,      // a quest step done
        Visit = 4,      // a merchant or chest visit done
        Level = 8,      // a level gained
        Restart = 16,   // the launcher asked for a restart: the last save of this process
    };

    constexpr uint32_t kNever = 0xFFFFFFFFu;            // sinceLastMs: nothing saved yet in this process
    constexpr uint32_t kQuestGapMs = 90u * 1000u;       // a quest is the progress worth keeping soonest; 90 s still
                                                        // avoids the double save of a quest + visit + level chain
    constexpr uint32_t kOtherGapMs = 10u * 60u * 1000u; // periodic, visit, level: the old periodic timer

    // Minimum for a set of pending causes: the smallest of their gaps, so one urgent cause is enough. An empty set
    // counts as a quest (the old behaviour: something wanted a save).
    inline uint32_t gapMs(uint8_t causes)
    {
        if (causes & Restart)
        {
            return 0;
        }
        if ((causes & Quest) || (causes & (Periodic | Visit | Level)) == 0)
        {
            return kQuestGapMs;
        }
        return kOtherGapMs;
    }

    // True when the save may be issued now; sinceLastMs is the ms since the last save of any kind, or kNever.
    inline bool saveNow(uint8_t causes, uint32_t sinceLastMs)
    {
        return sinceLastMs == kNever || sinceLastMs >= gapMs(causes);
    }

    // Ms still to wait (0 when saveNow).
    inline uint32_t waitMs(uint8_t causes, uint32_t sinceLastMs)
    {
        if (saveNow(causes, sinceLastMs))
        {
            return 0;
        }
        return gapMs(causes) - sinceLastMs;
    }

    // The main cause, for the log line "AgentSave: <label>: saving GAMEnn". The texts of the three old labels are kept
    // (tools grep "a restart coming", "10 minutes played", "a quest done"); level and visit are new.
    // Priority: restart > quest > level > visit > periodic.
    inline const char* label(uint8_t causes)
    {
        if (causes & Restart) return "a restart coming";
        if (causes & Quest) return "a quest done";
        if (causes & Level) return "a level gained";
        if (causes & Visit) return "a visit done";
        if (causes & Periodic) return "10 minutes played";
        return "a quest done";
    }

    // All pending causes, e.g. "quest visit"; empty for none. For the log, after the main label.
    inline std::string list(uint8_t causes)
    {
        std::string text;
        const struct { Cause cause; const char* name; } names[] = {
            {Restart, "restart"}, {Quest, "quest"}, {Level, "level"}, {Visit, "visit"}, {Periodic, "periodic"}};
        for (const auto& entry : names)
        {
            if (causes & entry.cause)
            {
                if (!text.empty())
                {
                    text += ' ';
                }
                text += entry.name;
            }
        }
        return text;
    }
}

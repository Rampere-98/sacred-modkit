#pragma once

// GoalHold: whether the goal followed, blocked for a short while, is held (the hero stays near it, farming) instead of
// the order turning to another goal too far to reach before it frees. Pure decision code, only std, so it can be
// tested without the game (tests/goal_hold_test.cpp). Wired in auto_attack.cpp questTarget (docs/propuestas/vaiven-metas.md).
//
// Why: a goal A blocked for 3 min (`no progress for 25 s ... the goal left 3 min`) sent the hero to a goal B 1200-1600
// tiles away; A was free again before B was reached and the hero turned back (A -> B -> A: 76 of 435 changes in A4,
// 86 of 541 in A5, ~4-5 h of the 47-63 h of each run).
#include <cstdint>

namespace GoalHold
{
    constexpr int64_t kShortBlockMs = 5 * 60 * 1000; // up to this a block counts as temporary (first step: 3 min)
    constexpr double kTilesPerSec = 1.8;             // the walk's median, A4/A5 2026-12-16
    constexpr int kMaxHoldsInRow = 2;                // then the order turns as before

    struct In
    {
        int64_t blockedLeftMs = 0; // the goal followed: ms until its block ends (<= 0: not blocked)
        double newWayTiles = -1.0; // way to the goal that would come first (< 0: unknown)
        int newTier = 0;           // its tier (QuestBook::Key::tier)
        bool newForced = false;    // ForceQuest names it
        int holdsInRow = 0;        // times this goal has been held, in a row
    };

    inline int64_t etaMs(double tiles)
    {
        return static_cast<int64_t>(tiles / kTilesPerSec * 1000.0);
    }

    // A block of the window not counted yet (holdUntil 0: none counted; else more than 5 s past the last one). The signed
    // difference alone is wrong once the tick count is above 2^31 (24.8 days up; review G1).
    inline bool countsNewBlock(uint32_t holdUntil, uint32_t blockEnd)
    {
        return holdUntil == 0 || static_cast<int32_t>(blockEnd - holdUntil) > 5000;
    }

    inline bool hold(const In& in)
    {
        if (in.blockedLeftMs <= 0 || in.blockedLeftMs > kShortBlockMs)
        {
            return false; // not blocked, or not for a short while
        }
        if (in.holdsInRow >= kMaxHoldsInRow)
        {
            return false; // held enough
        }
        if (in.newForced || in.newTier > 0)
        {
            return false; // an escort, a deadline: it goes first
        }
        if (in.newWayTiles < 0.0)
        {
            return true; // way unknown: not worth turning for it
        }
        return etaMs(in.newWayTiles) >= in.blockedLeftMs; // B is farther than waiting
    }
} // namespace GoalHold

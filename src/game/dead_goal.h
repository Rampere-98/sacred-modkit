#pragma once
// The pure decision of AutoAttack::deadGoal (auto_attack.cpp): no globals, no logging, no files, std only, so it
// compiles and runs outside the game (tests/dead_goal_test.cpp, CI job "unit-tests").
// A quest's goal that came to nothing: the first time only the travel's block; from the second on the quest waits
// after the whole list 1 h, 2 h, 4 h, 12 h, then 24 h (from the sixth warning on). Two warnings of one stretch under 10 min apart count once.
#include <algorithm>
#include <cstdint>
#include <optional>

namespace DeadGoal
{
    struct State
    {
        uint32_t until = 0;
        int untilDone = 0;
        int dead = 0;
    };

    enum class Kind
    {
        Ignored,   // number <= 0 or within the debounce: nothing changes
        First,     // dead == 1: only logged
        Penalized, // dead >= 2: `hours` set, until/untilDone updated
    };

    struct Result
    {
        Kind kind = Kind::Ignored;
        uint32_t hours = 0;
    };

    inline constexpr uint32_t kDebounceMs = 600000;
    inline constexpr uint32_t kHourMs = 3600000;

    // lastAt: when this quest's last warning was counted (the caller keeps it and sets it to `now` unless Ignored
    // because of number <= 0).
    inline Result decide(int32_t number, uint32_t now, std::optional<uint32_t> lastAt, State& k)
    {
        if (number <= 0)
        {
            return {};
        }
        if (lastAt && now - *lastAt < kDebounceMs)
        {
            return {};
        }
        ++k.dead;
        if (k.dead < 2)
        {
            return {Kind::First, 0};
        }
        static constexpr uint32_t kHours[] = {1, 2, 4, 12, 24};
        const uint32_t ms = kHourMs * kHours[std::min(k.dead - 2, 4)];
        k.until = now + ms;
        k.until = k.until ? k.until : 1;
        k.untilDone = 0;
        return {Kind::Penalized, ms / kHourMs};
    }
} // namespace DeadGoal

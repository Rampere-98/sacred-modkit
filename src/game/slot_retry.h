#pragma once
// SlotRetry: how long the weapon slots wait after a failed "no room in the backpack" before trying again (only std,
// unit-tested in CI: tests/slot_retry_test.cpp). A5 16-12: 522 lines in two episodes (07:54-07:59, 11:49-12:04), one try
// every 1.5-6 s for the same weapon while the pack had no 2x4 hole (docs/Atascos-2026-12-16.md §9).
#include <cstdint>

namespace SlotRetry
{
    // After the n-th failure in a row (n >= 1): 10 s, 30 s, 2 min, then 5 min.
    inline constexpr uint32_t delayMs(int fails)
    {
        return fails <= 1 ? 10000u : fails == 2 ? 30000u : fails == 3 ? 120000u : 300000u;
    }

    // True once `now` has reached `until` (0: never set). Differences are signed, so a tick-count wrap is harmless.
    inline constexpr bool due(uint32_t now, uint32_t until)
    {
        return until == 0 || static_cast<int32_t>(now - until) >= 0;
    }
} // namespace SlotRetry

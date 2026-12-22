// VisitAgain: how long a DQ_ giver already gone to waits before it is gone to again (only std, unit-tested in CI:
// tests/visit_again_test.cpp). A flat 30 min sent A5 back to the same givers (15029, 15024) every hour for nothing
// (docs/Revision-2026-12-16.md, «prueba 22-12», point 2): each visit that finds nothing waits four times longer.
#pragma once

#include <cstdint>

namespace VisitAgain
{
    inline constexpr uint32_t kFirstMs = 30u * 60000u;           // after the first visit
    inline constexpr uint32_t kMaxMs = 24u * 3600u * 1000u;      // never longer than a day

    // 30 min x 4^visits, at most 24 h: 30 min, 2 h, 8 h, 24 h, 24 h... A negative count is 0.
    inline uint32_t waitMs(int visits)
    {
        uint64_t wait = kFirstMs;
        for (int i = 0; i < visits && wait < kMaxMs; ++i)
        {
            wait *= 4;
        }
        return wait > kMaxMs ? kMaxMs : static_cast<uint32_t>(wait);
    }
}

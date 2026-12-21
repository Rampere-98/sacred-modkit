// MemGuard: when the process's free address space is too tight to load a save in place (only std, unit-tested in CI:
// tests/mem_guard_test.cpp). A4 and A5 (2026-12-18, docs/Rendimiento-2026-12-16.md) both died with c0000005 at
// Sacred.exe+25b239 4-6 s after a stuck hero's reload, the largest free piece at 31 MB and under 111 MB; the loads
// that lived had 255 MB at least in one piece.
#pragma once

#include <cstddef>

namespace MemGuard
{
    inline constexpr size_t kLargestMb = 300;     // the largest free piece a load in place wants
    inline constexpr size_t kTotalMb = 450;       // and the free space in all

    inline bool tooTightToLoad(size_t largestMb, size_t totalMb)
    {
        return largestMb < kLargestMb || totalMb < kTotalMb;
    }
}

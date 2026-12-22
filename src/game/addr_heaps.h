// AddrHeaps: which Windows heap holds the reserved memory the address-space census (addr_census.h) sees growing.
// Pure code over rows the caller read with GetProcessHeaps + HeapSummary; only std; tests in addr_heaps_test.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace AddrHeaps
{
    struct Row
    {
        uint64_t handle;       // the heap's handle (the base of its first segment)
        uint64_t allocated;    // HEAP_SUMMARY::cbAllocated
        uint64_t committed;    // HEAP_SUMMARY::cbCommitted
        uint64_t reserved;     // HEAP_SUMMARY::cbReserved
    };

    constexpr size_t kTop = 3;

    // True when `a` goes before `b`: the bigger reserved, then the bigger committed, then the lower handle.
    inline bool before(const Row& a, const Row& b)
    {
        if (a.reserved != b.reserved)
        {
            return a.reserved > b.reserved;
        }
        if (a.committed != b.committed)
        {
            return a.committed > b.committed;
        }
        return a.handle < b.handle;
    }

    // The `k` rows with the most reserved memory into out (biggest first); returns how many (min(n, k)).
    inline size_t top(const Row* rows, size_t n, Row* out, size_t k)
    {
        size_t used = 0;
        for (size_t i = 0; i < n; ++i)
        {
            Row r = rows[i];
            for (size_t j = 0; j < used; ++j)
            {
                if (before(r, out[j]))
                {
                    const Row t = out[j];
                    out[j] = r;
                    r = t;
                }
            }
            if (used < k)
            {
                out[used++] = r;
            }
        }
        return used;
    }

    // The sum of `reserved` (or committed) over all rows, minus what the rows in `out[0..m)` hold: «all the others».
    inline uint64_t restReserved(const Row* rows, size_t n, const Row* out, size_t m)
    {
        uint64_t all = 0, shown = 0;
        for (size_t i = 0; i < n; ++i)
        {
            all += rows[i].reserved;
        }
        for (size_t i = 0; i < m; ++i)
        {
            shown += out[i].reserved;
        }
        return all - shown;
    }

    // The heap whose handle lies inside [base, base + size), or -1: the region is that heap's first segment. A heap's
    // later segments are other allocations and do not match (the handle is only in the first).
    inline int ownerOf(const Row* rows, size_t n, uint64_t base, uint64_t size)
    {
        for (size_t i = 0; i < n; ++i)
        {
            if (rows[i].handle >= base && rows[i].handle < base + size)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // Which heap served a block of a known size: the one (matched by handle) whose cbAllocated rose by at least minDelta
    // between the two readings, the biggest rise if several; -1 when none did. Safe: no pointer is handed to a heap.
    inline int grewBy(const Row* beforeRows, size_t nb, const Row* afterRows, size_t na, uint64_t minDelta)
    {
        int best = -1;
        uint64_t bestDelta = 0;
        for (size_t i = 0; i < na; ++i)
        {
            uint64_t was = 0;
            for (size_t j = 0; j < nb; ++j)
            {
                if (beforeRows[j].handle == afterRows[i].handle)
                {
                    was = beforeRows[j].allocated;
                    break;
                }
            }
            const uint64_t delta = afterRows[i].allocated > was ? afterRows[i].allocated - was : 0;
            if (delta >= minDelta && delta > bestDelta)
            {
                best = static_cast<int>(i);
                bestDelta = delta;
            }
        }
        return best;
    }

    // «5 heaps: 0x1230000 res 640 com 410 alloc 380 MB (ours); 0x5a0000 res 300 com 220 alloc 90 MB; ... ; 2 others res 4 MB»
    // `ours` is a handle (0 = not known). Returns the length written (at most cap - 1).
    inline size_t format(const Row* rows, size_t n, uint64_t ours, char* buf, size_t cap)
    {
        if (!cap)
        {
            return 0;
        }
        Row best[kTop] = {};
        const size_t m = top(rows, n, best, kTop);
        size_t len = 0;
        int w = std::snprintf(buf, cap, "%zu heaps", n);
        len = w > 0 ? (static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : cap - 1) : 0;
        for (size_t i = 0; i < m && len + 1 < cap; ++i)
        {
            w = std::snprintf(buf + len, cap - len, "%s0x%llx res %llu com %llu alloc %llu MB%s", i ? "; " : ": ",
                              static_cast<unsigned long long>(best[i].handle),
                              static_cast<unsigned long long>(best[i].reserved >> 20),
                              static_cast<unsigned long long>(best[i].committed >> 20),
                              static_cast<unsigned long long>(best[i].allocated >> 20), best[i].handle == ours ? " (ours)" : "");
            len += w > 0 ? (static_cast<size_t>(w) < cap - len ? static_cast<size_t>(w) : cap - len - 1) : 0;
        }
        if (n > m && len + 1 < cap)
        {
            w = std::snprintf(buf + len, cap - len, "; %zu others res %llu MB", n - m,
                              static_cast<unsigned long long>(restReserved(rows, n, best, m) >> 20));
            len += w > 0 ? (static_cast<size_t>(w) < cap - len ? static_cast<size_t>(w) : cap - len - 1) : 0;
        }
        return len;
    }
}

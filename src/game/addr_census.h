#pragma once

// AddrCensus: what sits in the process's address space, to find what eats the largest free piece (A4: 2046 -> 31 MB in
// 47 h, A5: 2046 -> 111 MB in 63 h). Pure code over the regions VirtualQuery returns (sorted by base), only std, tests
// in tests/addr_census_test.cpp; the VirtualQuery walk and the log lines are in docs/propuestas/addr_census-cableado.md.
//
// Two things are worth knowing and the "free address space N MB, the largest piece M MB" lines do not say them:
//   - how the free space is cut (a few big pieces or many small ones) and WHERE the biggest ones are;
//   - which regions appeared inside a big free piece since the last census: those are what cut it.
#include <cstddef>
#include <cstdint>

namespace AddrCensus
{
    enum class Kind : uint8_t
    {
        Free,
        Private,    // committed, MEM_PRIVATE (heaps, VirtualAlloc'd buffers, textures' system copies)
        Image,      // committed, MEM_IMAGE (exe, dlls)
        Mapped,     // committed, MEM_MAPPED (file mappings: the .pak files)
        Reserved    // reserved only (not committed)
    };

    struct Region
    {
        uint64_t base;
        uint64_t size;
        Kind kind;
    };

    struct Piece
    {
        uint64_t base;
        uint64_t size;
    };

    constexpr size_t kTop = 4;

    struct Summary
    {
        uint32_t freeMb;           // all free space, MB
        uint32_t freePieces;       // how many separate free runs
        Piece top[kTop];           // the biggest free runs, biggest first (size 0 = unused)
        uint32_t privateMb, imageMb, mappedMb, reservedMb;
    };

    inline Summary summarize(const Region* r, size_t n)
    {
        Summary s{};
        uint64_t freeBytes = 0, priv = 0, img = 0, map = 0, res = 0;
        for (size_t i = 0; i < n; ++i)
        {
            switch (r[i].kind)
            {
            case Kind::Free:
            {
                freeBytes += r[i].size;
                ++s.freePieces;
                Piece p{r[i].base, r[i].size};
                for (size_t k = 0; k < kTop; ++k)
                {
                    if (p.size > s.top[k].size)
                    {
                        const Piece shifted = s.top[k];
                        s.top[k] = p;
                        p = shifted;
                    }
                }
                break;
            }
            case Kind::Private: priv += r[i].size; break;
            case Kind::Image: img += r[i].size; break;
            case Kind::Mapped: map += r[i].size; break;
            case Kind::Reserved: res += r[i].size; break;
            }
        }
        s.freeMb = static_cast<uint32_t>(freeBytes >> 20);
        s.privateMb = static_cast<uint32_t>(priv >> 20);
        s.imageMb = static_cast<uint32_t>(img >> 20);
        s.mappedMb = static_cast<uint32_t>(map >> 20);
        s.reservedMb = static_cast<uint32_t>(res >> 20);
        return s;
    }

    // The regions of `cur` (not free) that start inside a free piece of `prev` of at least minHoleMb: what cut the big
    // holes since the last census. Fills out[0..max) and returns how many there were in all (may exceed max).
    inline size_t newInHoles(const Region* prev, size_t np, const Region* cur, size_t nc, uint32_t minHoleMb, Region* out,
                             size_t max)
    {
        size_t found = 0;
        for (size_t i = 0; i < np; ++i)
        {
            if (prev[i].kind != Kind::Free || (prev[i].size >> 20) < minHoleMb)
            {
                continue;
            }
            const uint64_t lo = prev[i].base, hi = prev[i].base + prev[i].size;
            for (size_t j = 0; j < nc; ++j)
            {
                if (cur[j].kind != Kind::Free && cur[j].base >= lo && cur[j].base < hi)
                {
                    if (found < max)
                    {
                        out[found] = cur[j];
                    }
                    ++found;
                }
            }
        }
        return found;
    }

    // Log a census now? Every `everyN`-th reading, or when the largest piece moved by at least stepMb since the last one
    // logged: a quiet run writes little, a step down is always written.
    inline bool due(uint32_t reading, uint32_t everyN, uint32_t largestMb, uint32_t lastLoggedLargestMb, uint32_t stepMb)
    {
        const uint32_t diff = largestMb > lastLoggedLargestMb ? largestMb - lastLoggedLargestMb
                                                              : lastLoggedLargestMb - largestMb;
        return (everyN && reading % everyN == 0) || diff >= stepMb;
    }
}

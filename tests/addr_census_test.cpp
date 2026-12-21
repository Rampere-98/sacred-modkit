// Tests for AddrCensus (src/game/addr_census.h).
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/addr_census_test.cpp -o addr_census_test && ./addr_census_test
#include "addr_census.h"

#include <cstdint>
#include <cstdio>

using namespace AddrCensus;

static int g_failed = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

constexpr uint64_t MB(uint64_t n) { return n << 20; }

int main()
{
    // 0..16 image | 16..116 free | 116..124 private | 124..424 free | 424..428 mapped | 428..448 reserved | 448..498 free
    const Region prev[] = {{MB(0), MB(16), Kind::Image},    {MB(16), MB(100), Kind::Free}, {MB(116), MB(8), Kind::Private},
                           {MB(124), MB(300), Kind::Free}, {MB(424), MB(4), Kind::Mapped}, {MB(428), MB(20), Kind::Reserved},
                           {MB(448), MB(50), Kind::Free}};
    const Summary s = summarize(prev, 7);
    CHECK(s.freeMb == 450);
    CHECK(s.freePieces == 3);
    CHECK(s.top[0].size == MB(300) && s.top[0].base == MB(124));
    CHECK(s.top[1].size == MB(100) && s.top[1].base == MB(16));
    CHECK(s.top[2].size == MB(50) && s.top[2].base == MB(448));
    CHECK(s.top[3].size == 0);
    CHECK(s.privateMb == 8 && s.imageMb == 16 && s.mappedMb == 4 && s.reservedMb == 20);

    // A 12 MB private block lands in the middle of the 300 MB piece: it is cut into 76 and 212.
    const Region cur[] = {{MB(0), MB(16), Kind::Image},     {MB(16), MB(100), Kind::Free},  {MB(116), MB(8), Kind::Private},
                          {MB(124), MB(76), Kind::Free},    {MB(200), MB(12), Kind::Private}, {MB(212), MB(212), Kind::Free},
                          {MB(424), MB(4), Kind::Mapped},   {MB(428), MB(20), Kind::Reserved}, {MB(448), MB(50), Kind::Free}};
    const Summary c = summarize(cur, 9);
    CHECK(c.freeMb == 438 && c.freePieces == 4);
    CHECK(c.top[0].size == MB(212) && c.top[1].size == MB(100) && c.top[2].size == MB(76) && c.top[3].size == MB(50));

    Region out[4] = {};
    CHECK(newInHoles(prev, 7, cur, 9, 64, out, 4) == 1);
    CHECK(out[0].base == MB(200) && out[0].size == MB(12) && out[0].kind == Kind::Private);
    // A threshold above the 100 MB piece's size leaves only the 300 MB one; above 300 nothing.
    CHECK(newInHoles(prev, 7, cur, 9, 301, out, 4) == 0);
    // The block at 116 MB is the end of the first piece (exclusive), not inside it; the first piece's own edge is not new.
    CHECK(newInHoles(prev, 7, prev, 7, 64, out, 4) == 0);
    // More found than room: counted all the same.
    const Region many[] = {{MB(0), MB(1000), Kind::Free}};
    const Region full[] = {{MB(10), MB(1), Kind::Private}, {MB(20), MB(1), Kind::Private}, {MB(30), MB(1), Kind::Private}};
    CHECK(newInHoles(many, 1, full, 3, 64, out, 2) == 3);

    // Every 6th reading, or a step of 32 MB in the largest piece.
    CHECK(due(6, 6, 500, 500, 32));
    CHECK(!due(5, 6, 500, 500, 32));
    CHECK(due(5, 6, 400, 500, 32));        // down 100
    CHECK(due(5, 6, 540, 500, 32));        // up 40
    CHECK(!due(5, 6, 520, 500, 32));
    CHECK(due(5, 0, 200, 500, 32));        // everyN 0: only the steps
    CHECK(!due(6, 0, 500, 500, 32));

    if (g_failed)
    {
        std::printf("addr_census_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("addr_census_test: all passed\n");
    return 0;
}

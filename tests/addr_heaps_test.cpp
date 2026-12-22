// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/addr_heaps_test.cpp -o addr_heaps_test && ./addr_heaps_test
#include "addr_heaps.h"

#include <cstdio>
#include <cstring>
#include <string>

static int g_fail = 0;
#define CHECK(c)                                                          \
    do                                                                    \
    {                                                                     \
        if (!(c))                                                         \
        {                                                                 \
            std::printf("FAIL line %d: %s\n", __LINE__, #c);              \
            ++g_fail;                                                     \
        }                                                                 \
    } while (0)

constexpr uint64_t MB = 1ull << 20;

int main()
{
    using AddrHeaps::Row;
    const Row rows[] = {{0x230000, 10 * MB, 20 * MB, 100 * MB},
                        {0x5a0000, 90 * MB, 220 * MB, 300 * MB},
                        {0x1230000, 380 * MB, 410 * MB, 640 * MB},
                        {0x7000000, 1 * MB, 2 * MB, 300 * MB},     // same reserved as 0x5a0000, less committed
                        {0x9000000, 0, 1 * MB, 4 * MB}};
    Row out[3] = {};
    CHECK(AddrHeaps::top(rows, 5, out, 3) == 3);
    CHECK(out[0].handle == 0x1230000 && out[1].handle == 0x5a0000 && out[2].handle == 0x7000000);
    CHECK(AddrHeaps::top(rows, 2, out, 3) == 2 && out[0].handle == 0x5a0000);
    CHECK(AddrHeaps::top(rows, 0, out, 3) == 0);
    CHECK(AddrHeaps::top(rows, 5, out, 3) == 3);   // the two calls above overwrote out
    CHECK(AddrHeaps::restReserved(rows, 5, out, 3) == (100 + 4) * MB);   // 0x230000 and 0x9000000 are the others
    CHECK(AddrHeaps::ownerOf(rows, 5, 0x1200000, 0x200000) == 2);        // the handle is inside the region
    CHECK(AddrHeaps::ownerOf(rows, 5, 0x1240000, 0x200000) == -1);       // after the handle: none
    CHECK(AddrHeaps::ownerOf(rows, 5, 0x5a0000, 1) == 1);                // the handle is its base: first byte counts
    // which heap grew by an 8 MB block: matched by handle, not by position
    Row after[5];
    std::memcpy(after, rows, sizeof rows);
    after[3].allocated += 8 * MB;
    after[1].allocated += 1 * MB;
    CHECK(AddrHeaps::grewBy(rows, 5, after, 5, 7 * MB) == 3);
    CHECK(AddrHeaps::grewBy(rows, 5, after, 5, 9 * MB) == -1);           // none rose that much
    after[0].allocated += 8 * MB + 1;
    CHECK(AddrHeaps::grewBy(rows, 5, after, 5, 7 * MB) == 0);            // the biggest rise wins
    // a heap that did not exist before counts from zero
    Row fresh[1] = {{0xabc0000, 9 * MB, 9 * MB, 32 * MB}};
    CHECK(AddrHeaps::grewBy(rows, 5, fresh, 1, 8 * MB) == 0);
    // the log text
    char buf[300];
    const size_t len = AddrHeaps::format(rows, 5, 0x1230000, buf, sizeof buf);
    const std::string s(buf);
    CHECK(len == s.size());
    CHECK(s.rfind("5 heaps: 0x1230000 res 640 com 410 alloc 380 MB (ours); 0x5a0000 res 300 com 220 alloc 90 MB; ", 0) == 0);
    CHECK(s.find("; 2 others res 104 MB") != std::string::npos);
    CHECK(s.find("(ours)", s.find("0x5a0000")) == std::string::npos);    // only one heap is marked
    // a short buffer is cut, never overrun, always terminated
    char small[24];
    std::memset(small, 'x', sizeof small);
    const size_t l2 = AddrHeaps::format(rows, 5, 0, small, sizeof small);
    CHECK(l2 < sizeof small && small[l2] == '\0');
    CHECK(AddrHeaps::format(rows, 5, 0, buf, 0) == 0);
    // fewer rows than the top: no «others»
    CHECK(std::string(buf, AddrHeaps::format(rows, 2, 0, buf, sizeof buf)).find("others") == std::string::npos);
    std::printf(g_fail ? "%d FAILED\n" : "addr_heaps_test: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}

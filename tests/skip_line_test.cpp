// Tests for SkipLine (src/game/skip_line.h), one line of SacredBild-skips.txt.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/skip_line_test.cpp -o skip_line_test && ./skip_line_test
#include "dead_goal.h"
#include "skip_line.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

using namespace SkipLine;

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

static constexpr long long kNow = 1800000000LL;   // a wall-clock time, Unix seconds
static constexpr unsigned long kHourMs = 3600000ul;

int main()
{
    // 1. Older lines with 6, 7, 8 and 9 columns read; the missing ones are 0 and `left` stays as written.
    {
        Line l;
        CHECK(parse("15058 2 40 7 1 1800000", kNow, l));
        CHECK(l.columns == 6 && l.number == 15058 && l.count == 2 && l.level == 40 && l.done == 7 && l.failed == 1);
        CHECK(l.left == 1800000ul && l.untilDone == 0 && l.dead == 0 && l.fruitless == 0);
        CHECK(parse("15058 2 40 7 1 1800000 9", kNow, l));
        CHECK(l.columns == 7 && l.untilDone == 9 && l.dead == 0 && l.fruitless == 0);
        CHECK(parse("15058 2 40 7 1 1800000 9 2", kNow, l));
        CHECK(l.columns == 8 && l.dead == 2 && l.fruitless == 0);
        CHECK(parse("15058 2 40 7 1 1800000 9 2 3\n", kNow, l));
        CHECK(l.columns == 9 && l.fruitless == 3 && l.left == 1800000ul);
    }
    // 2. Rubbish and short lines are refused.
    {
        Line l;
        CHECK(!parse("", kNow, l));
        CHECK(!parse("\n", kNow, l));
        CHECK(!parse("hello world", kNow, l));
        CHECK(!parse("1 2 3 4 5", kNow, l));
    }
    // 3. A line of 6-9 columns with a `left` over 24 h is cut to 24 h.
    {
        Line l;
        CHECK(parse("1 1 1 1 1 4000000000 0 0 4", kNow, l));
        CHECK(l.left == kMaxLeftMs);
    }
    // 4. A 10-column line: the wall-clock end rules, and the stale `left` is ignored.
    {
        Line l;
        const long long end = kNow + 6 * 3600;   // 6 h from now
        char text[160];
        std::snprintf(text, sizeof(text), "15058 3 40 7 1 99 0 0 3 %lld", end);
        CHECK(parse(text, kNow, l));
        CHECK(l.columns == 10 && l.left == 6 * kHourMs);
        CHECK(parse(text, kNow + 6 * 3600 - 1, l) && l.left == 1000ul);
        CHECK(parse(text, kNow + 6 * 3600, l) && l.left == 0);   // over
        CHECK(parse(text, kNow + 7 * 3600, l) && l.left == 0);
        std::snprintf(text, sizeof(text), "15058 3 40 7 1 99 0 0 3 %lld", kNow + 10 * 24 * 3600LL);
        CHECK(parse(text, kNow, l) && l.left == kMaxLeftMs);     // a clock set far ahead: 24 h at most
        CHECK(parse("15058 3 40 7 1 99 0 0 3 0", kNow, l) && l.left == 0);
        CHECK(parse("15058 3 40 7 1 99 0 0 3 -5", kNow, l) && l.left == 0);
    }
    // 5. P3's case: a park of 24 h written once, the game restarted 48 times 30 min apart with no rewrite in between:
    //    the end stays 24 h after the write, however often it is read.
    {
        char text[160];
        std::snprintf(text, sizeof(text), "1 3 1 1 1 %lu 0 0 4 %lld", 24 * kHourMs, endUnix(24 * kHourMs, kNow));
        long long wall = kNow;
        Line l;
        for (int i = 0; i < 48; ++i)
        {
            wall += 1800;
            CHECK(parse(text, wall, l));
        }
        CHECK(l.left == 0);   // 24 h of wall time went by: the park is over, it did not slide
        CHECK(parse(text, kNow + 3600, l) && l.left == 23 * kHourMs);
    }
    // 6. Writing: no park writes 0; a park writes now + seconds left; round trip.
    {
        CHECK(endUnix(0, kNow) == 0);
        CHECK(endUnix(1500, kNow) == kNow + 1);
        CHECK(endUnix(kHourMs, kNow) == kNow + 3600);
        CHECK(leftFromEnd(endUnix(kHourMs, kNow), kNow) == kHourMs);
        CHECK(leftFromEnd(0, kNow) == 0);
    }
    // 7. An old reader (8 conversions) of a new line: the first 8 numbers are the same.
    {
        int number = 0, count = 0, level = 0, done = 0, failed = 0, untilDone = 0, dead = 0;
        unsigned long left = 0;
        const int cols = std::sscanf("15058 3 40 7 1 5000 9 2 3 1800003600", "%d %d %d %d %d %lu %d %d", &number, &count,
                                     &level, &done, &failed, &left, &untilDone, &dead);
        CHECK(cols == 8 && number == 15058 && left == 5000ul && untilDone == 9 && dead == 2);
    }
    // 8. DeadGoal's step survives a restart of the process (review 21-12, D1): `dead` is the 8th column and the park's end
    //    the 10th (wall clock), written by writeSkips and read by readSkips. A 12 h park written, read again 1 h later.
    {
        DeadGoal::State st;
        uint32_t tick = 100000;
        std::optional<uint32_t> last;
        DeadGoal::Result r;
        for (int i = 0; i < 4; ++i)   // warnings 1..4: the 4th is the 12 h step
        {
            r = DeadGoal::decide(1113, tick, last, st);
            last = tick;
            tick += DeadGoal::kDebounceMs + 1000;
        }
        CHECK(st.dead == 4 && r.hours == 4);   // 1 h, 2 h, 4 h: the third penalty (dead 4) is 4 h
        r = DeadGoal::decide(1113, tick, last, st);
        CHECK(st.dead == 5 && r.hours == 12);
        const unsigned long leftMs = static_cast<unsigned long>(st.until - tick);
        char text[160];
        std::snprintf(text, sizeof(text), "1113 0 40 0 0 %lu 0 %d 0 %lld", leftMs, st.dead, endUnix(leftMs, kNow));
        Line l;
        CHECK(parse(text, kNow + 3600, l));   // the process restarted an hour later
        CHECK(l.dead == 5 && l.left == 11 * kHourMs);
        st.dead = l.dead;                     // and the next warning goes on to the 24 h step
        r = DeadGoal::decide(1113, 5000, std::nullopt, st);
        CHECK(st.dead == 6 && r.hours == 24);
    }

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("skip_line_test: all passed\n");
    return EXIT_SUCCESS;
}

#pragma once
// One line of SacredBild-skips.txt, parsed and formatted outside the game (std only: tests/skip_line_test.cpp, CI job
// "unit-tests"; auto_attack.cpp's readSkips/writeSkips use it). A line is a quest:
//   number count level done failed ms-left untilDone dead fruitless end-unix
// Older files have 6 to 9 columns (the later ones read as 0). From the 10th column on the park's end is a wall-clock
// time (Unix seconds): the ms left stand still while the game is closed, so a park of 6 h or 24 h would slide with every
// restart if only they were kept (review 59b680dc P3). An older dll reading a new line ignores the 10th column.
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace SkipLine
{
    inline constexpr unsigned long kMaxLeftMs = 86400000ul;   // no park is longer than 24 h (P7)

    struct Line
    {
        int number = 0, count = 0, level = 0, done = 0, failed = 0, untilDone = 0, dead = 0, fruitless = 0;
        unsigned long left = 0;   // ms of the park left, from the wall-clock end when the line has one
        int columns = 0;          // how many columns were read
    };

    // The wall-clock end (Unix seconds) to write for a park with `leftMs` left; 0 = no park.
    inline long long endUnix(unsigned long leftMs, long long wallNow)
    {
        return leftMs ? wallNow + static_cast<long long>(leftMs / 1000ul) : 0;
    }

    // The ms left, from a wall-clock end read from a line: 0 when it is over (or none), at most 24 h.
    inline unsigned long leftFromEnd(long long end, long long wallNow)
    {
        if (end <= 0)
        {
            return 0;
        }
        const long long secs = std::clamp<long long>(end - wallNow, 0, 86400);
        return static_cast<unsigned long>(secs) * 1000ul;
    }

    // False when the line holds fewer than 6 numbers (rubbish): `out` is then not to be used.
    inline bool parse(const char* text, long long wallNow, Line& out)
    {
        Line l;
        long long end = 0;
        l.columns = std::sscanf(text, "%d %d %d %d %d %lu %d %d %d %lld", &l.number, &l.count, &l.level, &l.done,
                                &l.failed, &l.left, &l.untilDone, &l.dead, &l.fruitless, &end);
        if (l.columns < 6)
        {
            return false;
        }
        l.left = std::min(l.left, kMaxLeftMs);
        if (l.columns >= 10)
        {
            l.left = leftFromEnd(end, wallNow);
        }
        out = l;
        return true;
    }
} // namespace SkipLine

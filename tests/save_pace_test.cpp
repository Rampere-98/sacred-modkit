// Tests for SavePace (src/game/save_pace.h): the minimum gap between two game saves of the agent.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/save_pace_test.cpp -o save_pace_test && ./save_pace_test
// Cases from docs/Rendimiento-2026-12-16.md section 8.4 (A4/A5, b681714a: saves 15 s to 5 min after another one).
#include "save_pace.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace SavePace;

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

constexpr uint32_t S = 1000;
constexpr uint32_t MIN = 60 * S;

static uint8_t mask(int a, int b = 0)
{
    return static_cast<uint8_t>(a | b);
}

int main()
{
    // 1. The first save of a process never waits, whatever the cause.
    {
        CHECK(saveNow(mask(Periodic), kNever));
        CHECK(saveNow(mask(Quest), kNever));
        CHECK(saveNow(mask(Visit), kNever));
        CHECK(waitMs(mask(Level), kNever) == 0u);
    }

    // 2. A restart never waits, not even 1 ms after another save, and not when merged with a slower cause.
    {
        CHECK(saveNow(mask(Restart), 0));
        CHECK(saveNow(mask(Restart), 1));
        CHECK(saveNow(mask(Restart, Periodic), 1));
        CHECK(waitMs(mask(Restart, Visit), 5 * S) == 0u);
    }

    // 3. Real A4/A5 saves that came too soon (seconds since the previous save -> wait that is left).
    {
        CHECK(!saveNow(mask(Periodic), 280 * S));        // a periodic 280 s after a quest save
        CHECK(waitMs(mask(Periodic), 280 * S) == 320u * S);
        CHECK(saveNow(mask(Quest), 235 * S));            // a quest 235 s after a periodic one: past the 90 s gap
        CHECK(waitMs(mask(Quest), 235 * S) == 0u);
        CHECK(!saveNow(mask(Quest), 15 * S));            // a quest 15 s after a periodic one (the worst pair seen)
        CHECK(waitMs(mask(Quest), 15 * S) == 75u * S);
        CHECK(waitMs(mask(Quest), 61 * S) == 29u * S);
        CHECK(waitMs(mask(Periodic), 612 * S) == 0u);
    }

    // 4. Saves that are fine as they are: exactly at the gap and past it.
    {
        CHECK(saveNow(mask(Quest), 90 * S));
        CHECK(!saveNow(mask(Quest), 90 * S - 1));
        CHECK(saveNow(mask(Periodic), 10 * MIN));
        CHECK(!saveNow(mask(Periodic), 10 * MIN - 1));
        CHECK(saveNow(mask(Periodic), 925 * S));         // a periodic 925 s after the last one: as before
        CHECK(waitMs(mask(Periodic), 925 * S) == 0u);
        CHECK(waitMs(mask(Quest), 90 * S) == 0u);
    }

    // 5. Visit and level use the long gap, like the periodic one.
    {
        CHECK(!saveNow(mask(Visit), 9 * MIN));
        CHECK(saveNow(mask(Visit), 10 * MIN));
        CHECK(!saveNow(mask(Level), 9 * MIN));
        CHECK(waitMs(mask(Level), 4 * MIN) == 6u * MIN);
    }

    // 6. Several causes pending at once: the smallest gap wins (a quest done during a visit is a quest).
    {
        CHECK(saveNow(mask(Quest, Visit), 90 * S));
        CHECK(!saveNow(mask(Quest, Visit), 89 * S));
        CHECK(saveNow(mask(Quest, Periodic), 91 * S));
        CHECK(!saveNow(mask(Visit, Level), 599 * S));
        CHECK(saveNow(mask(Visit, Level), 600 * S));
        CHECK(gapMs(mask(Periodic, Visit)) == kOtherGapMs);
        // Nothing pending (should not happen): the old behaviour, a quest's gap.
        CHECK(gapMs(0) == kQuestGapMs);
    }

    // 7. The unsigned tick difference survives the 49.7-day wrap: now = 5, last save at 0xFFFFFF00.
    {
        const uint32_t last = 0xFFFFFF00u;
        const uint32_t now = 5;
        const uint32_t since = now - last;                // 261 ms
        CHECK(since == 261u);
        CHECK(!saveNow(mask(Quest), since));
        CHECK(waitMs(mask(Quest), since) == kQuestGapMs - 261u);
    }

    // 8. Labels: the three old texts are kept, the main cause is the most urgent one, list() names them all.
    {
        const std::string restart = label(mask(Restart, Periodic));
        CHECK(restart == "a restart coming");
        CHECK(std::string(label(mask(Periodic))) == "10 minutes played");
        CHECK(std::string(label(mask(Quest, Visit))) == "a quest done");
        CHECK(std::string(label(mask(Level, Visit))) == "a level gained");
        CHECK(std::string(label(mask(Visit))) == "a visit done");
        CHECK(std::string(label(0)) == "a quest done");
        CHECK(list(mask(Quest, Visit)) == "quest visit");
        CHECK(list(mask(Periodic)) == "periodic");
        CHECK(list(mask(Restart, Periodic)) == "restart periodic");
        CHECK(list(0).empty());
    }

    // 9. Replay of the 24 saves A4 made between hour 10 and hour 13.4 of its run (b681714a), fed to the pacing as
    //    wishes: a wish merges into what is pending, and the save is issued the first second the pacing allows it.
    //    Seconds since the first of them; P = periodic, Q = quest done (the three "quest done" causes are all Q here).
    {
        struct Wish
        {
            uint32_t at;
            uint8_t cause;
        };
        const std::vector<Wish> wishes = {
            {0, Periodic},     {280, Periodic},   {834, Periodic},   {1894, Periodic},  {2330, Quest},
            {2565, Quest},     {3071, Periodic},  {3688, Periodic},  {4434, Quest},     {5071, Periodic},
            {5751, Periodic},  {5766, Quest},     {6691, Periodic},  {6752, Quest},     {7364, Periodic},
            {7473, Periodic},  {8012, Periodic},  {8669, Periodic},  {10055, Quest},    {10929, Quest},
            {11148, Periodic}, {11635, Periodic}, {11738, Quest},    {12205, Periodic}};
        // Worked by simulation of the rule above with a 90 s quest gap and a 600 s gap for the rest.
        const std::vector<uint32_t> expected = {0,    600,  1200, 1894, 2330, 2565,  3165,  3765,  4434,  5071,  5751,
                                                5841, 6691, 6781, 7381, 7981, 8581,  9181,  10055, 10929, 11529, 11738};
        std::vector<uint32_t> saved;
        size_t next = 0;
        uint8_t pending = 0;
        uint32_t last = kNever;
        for (uint32_t second = 0; second < 12300; ++second)
        {
            while (next < wishes.size() && wishes[next].at == second)
            {
                pending = static_cast<uint8_t>(pending | wishes[next].cause);
                ++next;
            }
            if (pending && saveNow(pending, last == kNever ? kNever : (second - last) * S))
            {
                saved.push_back(second);
                last = second;
                pending = 0;
            }
        }
        CHECK(wishes.size() == 24u);
        CHECK(saved == expected);                        // 22 saves instead of 24
        for (size_t i = 1; i < saved.size(); ++i)
        {
            CHECK(saved[i] - saved[i - 1] >= 90u);       // never under the quest gap
        }
    }

    if (g_failed)
    {
        std::printf("save_pace_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("save_pace_test: all passed\n");
    return 0;
}

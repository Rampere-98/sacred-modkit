// Tests for MemWarn (src/game/mem_warn.h): the early warning before the address space is too tight to load in place.
// Build: g++ -std=c++20 -Wall -Wextra -Isrc/game tests/mem_warn_test.cpp -o mem_warn_test && ./mem_warn_test
// Readings (largest piece MB, all free MB) from the "AgentSave: free address space" lines of A4 and A5, 17-19 Dec 2026.
#include "mem_warn.h"

#include <cstdint>
#include <cstdio>

using namespace MemWarn;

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

static Window window(Reading a, Reading b, Reading c)
{
    Window w{};
    push(w, a);
    push(w, b);
    push(w, c);
    return w;
}

int main()
{
    // 1. A fresh process and every healthy reading: nothing to do.
    {
        Window w{};
        CHECK(assess(w) == Level::Ok);
        push(w, {2046, 2958});
        CHECK(assess(w) == Level::Ok);
        CHECK(assess(window({1038, 1201}, {1070, 1567}, {686, 940})) == Level::Ok);
    }

    // 2. A4, hour 7.7 to 8.3: 590 -> 526 -> 366 MB. The fall to 366 is the first warning (17 h before the first under 300).
    {
        CHECK(assess(window({590, 718}, {590, 782}, {526, 654})) == Level::Ok);
        CHECK(assess(window({590, 782}, {526, 654}, {366, 669})) == Level::CloseSoon);
        CHECK(assess(window({526, 654}, {366, 669}, {366, 798})) == Level::CloseSoon);   // flat under 400: still
    }

    // 3. A5, hour 61 to 62.5: 175 -> 303 -> 367 is a piece freed (no warning), then 367 -> 207 -> 111 is the end.
    {
        CHECK(assess(window({175, 435}, {175, 595}, {303, 627})) == Level::Ok);       // rose: not now
        CHECK(assess(window({175, 595}, {303, 627}, {367, 739})) == Level::Ok);
        CHECK(assess(window({303, 627}, {367, 739}, {367, 705})) == Level::CloseSoon);
        CHECK(assess(window({367, 579}, {367, 675}, {367, 643})) == Level::CloseSoon);
        CHECK(assess(window({367, 675}, {367, 643}, {207, 385})) == Level::CloseNow); // under 300
        CHECK(assess(window({367, 643}, {207, 385}, {111, 323})) == Level::CloseNow);
    }

    // 4. A4's last 3 h: 255 MB for hours (CloseNow, a load would be shut by MemGuard), then 63 and 31.
    {
        CHECK(assess(window({256, 676}, {255, 611}, {255, 579})) == Level::CloseNow);
        CHECK(assess(window({255, 505}, {63, 193}, {31, 161})) == Level::CloseNow);
        CHECK(assess(window({700, 450}, {700, 500}, {700, 440})) == Level::CloseNow); // all free under 450: MemGuard's own
    }

    // 5. The projection: a fall over three readings that lands under 300 two readings on, from under 600.
    {
        CHECK(assess(window({700, 900}, {500, 800}, {430, 760})) == Level::CloseSoon);   // 430 - 135 = 295
        CHECK(assess(window({800, 900}, {700, 900}, {560, 900})) == Level::Ok);         // 560 - 120 = 440
        CHECK(assess(window({900, 900}, {500, 900}, {430, 900})) == Level::CloseSoon);  // 430 - 235
        CHECK(assess(window({430, 900}, {500, 900}, {450, 900})) == Level::Ok);         // not falling over the three
    }

    // 6. All free low with a middling piece: the total rule.
    {
        CHECK(assess(window({700, 700}, {700, 700}, {450, 520})) == Level::CloseSoon);
        CHECK(assess(window({700, 700}, {700, 700}, {520, 520})) == Level::Ok);         // piece above 500
        CHECK(assess(window({700, 700}, {700, 700}, {450, 560})) == Level::Ok);         // total above 550
    }

    // 7. Fewer than three readings: the ones there are.
    {
        Window w{};
        push(w, {366, 669});
        CHECK(assess(w) == Level::CloseSoon);
        push(w, {420, 700});
        CHECK(assess(w) == Level::Ok);                                                  // rose, 420
        CHECK(w.n == 2);
    }

    // 8. push keeps the last three.
    {
        Window w{};
        for (uint32_t i = 1; i <= 5; ++i)
        {
            push(w, {i * 100, i * 200});
        }
        CHECK(w.n == 3);
        CHECK(w.r[0].largestMb == 300 && w.r[1].largestMb == 400 && w.r[2].largestMb == 500);
    }

    // 9. The calm moment and the decision.
    {
        const Calm calmHero{true, false, false, 60 * S, 600 * S};
        Calm fighting = calmHero;
        fighting.sinceFightMs = 3 * S;
        Calm justLoaded = calmHero;
        justLoaded.sinceActionMs = 30 * S;
        Calm inShop = calmHero;
        inShop.shopOrTalk = true;
        Calm dead = calmHero;
        dead.alive = false;
        CHECK(calm(calmHero));
        CHECK(!calm(fighting));
        CHECK(!calm(justLoaded));
        CHECK(!calm(inShop));
        CHECK(!calm(dead));

        CHECK(closeNow(Level::CloseSoon, calmHero, 40 * MIN, 0));
        CHECK(!closeNow(Level::Ok, calmHero, 40 * MIN, 0));
        CHECK(!closeNow(Level::CloseNow, calmHero, 29 * MIN, 0));                       // a young process: never
        CHECK(!closeNow(Level::CloseSoon, fighting, 40 * MIN, 10 * MIN));               // not calm, not waited enough
        CHECK(!closeNow(Level::CloseSoon, inShop, 40 * MIN, 29 * MIN));
        CHECK(closeNow(Level::CloseSoon, inShop, 40 * MIN, 30 * MIN));                  // 30 min of no calm: goes anyway
        CHECK(!closeNow(Level::CloseSoon, dead, 40 * MIN, 60 * MIN));                   // never with the hero dead
        CHECK(!closeNow(Level::CloseNow, fighting, 40 * MIN, 4 * MIN));
        CHECK(!closeNow(Level::CloseNow, fighting, 40 * MIN, 5 * MIN));                 // fighting 3 s ago: not yet
        Calm fought = fighting;
        fought.sinceFightMs = 6 * S;
        CHECK(closeNow(Level::CloseNow, fought, 40 * MIN, 5 * MIN));
    }

    // pushAt: a reading seconds after the last (a save's) takes its place and does not hide the fall.
    {
        Window w{};
        pushAt(w, {700, 2000}, 1000);
        pushAt(w, {560, 2000}, 301000);
        pushAt(w, {420, 2000}, 601000);
        CHECK(assess(w) == Level::CloseSoon);       // 420 < 300 + (700 - 420) / 2
        pushAt(w, {420, 2000}, 607000);             // the save, 6 s later
        CHECK(w.n == 3 && w.r[0].largestMb == 700 && w.r[1].largestMb == 560 && w.r[2].largestMb == 420);
        CHECK(assess(w) == Level::CloseSoon);
        Window old{};                               // what push alone did: the fall hidden
        push(old, {700, 2000});
        push(old, {560, 2000});
        push(old, {420, 2000});
        push(old, {420, 2000});
        CHECK(assess(old) == Level::Ok);
        pushAt(w, {410, 2000}, 907000);             // five minutes on: a reading of its own
        CHECK(w.r[0].largestMb == 560 && w.r[2].largestMb == 410);
    }

    // giveUpSave: the close's save waited for past the 10 min while a load in place still fits (A4, 22-12 14:23).
    {
        CHECK(!giveUpSave(9u * 60u * 1000u, {100, 200}));           // the first 10 min, whatever the space
        CHECK(!giveUpSave(10u * 60u * 1000u, {367, 598}));          // A4's reading: room to wait
        CHECK(!giveUpSave(29u * 60u * 1000u, {367, 598}));
        CHECK(giveUpSave(30u * 60u * 1000u, {367, 598}));           // 30 min at most
        CHECK(giveUpSave(10u * 60u * 1000u, {299, 598}));           // a load in place would not fit: no waiting
        CHECK(giveUpSave(10u * 60u * 1000u, {367, 449}));
    }

    if (g_failed)
    {
        std::printf("mem_warn_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("mem_warn_test: all passed\n");
    return 0;
}

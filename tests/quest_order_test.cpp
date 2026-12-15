// Characterization tests for QuestOrder::before (src/game/quest_order_rules.h), the comparator questTarget sorts the
// quest book with. Build: g++ -std=c++20 -Isrc/game tests/quest_order_test.cpp -o quest_order_test && ./quest_order_test
#include "quest_order_rules.h"

#include <algorithm>
#include <cstdio>
#include <vector>

using namespace QuestOrder;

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

static constexpr int kCount = 100;  // stand-in for kOrderCount

static Key mk(int number, int rank)
{
    Key k;
    k.number = number;
    k.rank = rank;
    return k;
}

static bool lt(const Key& a, const Key& b, int force = 0)
{
    return before(a, b, force, kCount);
}

int main()
{
    // 1. A blocked goal goes last, whatever else it has.
    {
        Key a = mk(1, 5), b = mk(2, 50);
        a.blocked = true;
        b.tier = -1;
        CHECK(lt(b, a));
        CHECK(!lt(a, b));
    }
    // 2. ForceQuest puts its quest first, but never ahead of the blocked rule.
    {
        Key a = mk(1405, 90), b = mk(402, 10);
        b.tier = 2;
        CHECK(lt(a, b, 1405));
        CHECK(!lt(a, b, 0));
        a.blocked = true;
        CHECK(!lt(a, b, 1405));
    }
    // 3. Tier: deadline (2) > lost if left (1) > normal (0) > last (-1).
    {
        Key d = mk(1, 50), l = mk(2, 50), n = mk(3, 1), z = mk(4, 1);
        d.tier = 2;
        l.tier = 1;
        z.tier = -1;
        CHECK(lt(d, l) && lt(l, n) && lt(n, z));
        CHECK(!lt(z, n));
    }
    // 4. A kept goal stays first within its tier, ahead of a cheaper band goal (the owner's persistence rule).
    {
        Key kept = mk(501, 40), cheap = mk(502, 41);
        kept.kept = true;
        kept.band = cheap.band = true;
        kept.cost = 900;
        cheap.cost = 5;
        CHECK(lt(kept, cheap));
        CHECK(!lt(cheap, kept));
    }
    // 5. Kept but skipped (rank after the list, A3 501 2026-11-17): it is no longer kept first.
    {
        Key skipped = mk(501, kCount + 1), other = mk(502, 3);
        skipped.kept = true;
        CHECK(lt(other, skipped));
        skipped.rank = kCount;  // the last place of the list still counts as kept
        CHECK(lt(skipped, other));
    }
    // 6. Tier does not lose to kept: a deadline quest goes before the kept normal one.
    {
        Key kept = mk(1, 1), dl = mk(2, 90);
        kept.kept = true;
        dl.tier = 2;
        dl.minutesLeft = 30;
        CHECK(lt(dl, kept));
    }
    // 7. Deadlines: the soonest first; the same minutes fall through to the next rules.
    {
        Key a = mk(1, 9), b = mk(2, 3);
        a.tier = b.tier = 2;
        a.minutesLeft = 20;
        b.minutesLeft = 90;
        CHECK(lt(a, b) && !lt(b, a));
        b.minutesLeft = 20;
        CHECK(lt(b, a));  // equal deadline: lower rank
    }
    // 8. A quest in the book goes before one only offered; both in the book by book place.
    {
        Key taken = mk(1, 80), offered = mk(2, 1);
        taken.book = 4;
        CHECK(lt(taken, offered) && !lt(offered, taken));
        Key t2 = mk(3, 1);
        t2.book = 2;
        CHECK(lt(t2, taken) && !lt(taken, t2));
    }
    // 9. The level band: in band before out, and among those by cost, not rank (15001 at level 1 vs the 35-42 band).
    {
        Key low = mk(15001, 10), inBand = mk(54, 60);
        inBand.band = true;
        inBand.cost = 200;
        CHECK(lt(inBand, low));
        Key b2 = mk(1402, 70);
        b2.band = true;
        b2.cost = 40;
        CHECK(lt(b2, inBand));  // cheaper band goal first even with a worse rank
    }
    // 10. Out of the band, the campaign's order, then distance.
    {
        Key a = mk(1, 5), b = mk(2, 6);
        a.distance = 900;
        b.distance = 10;
        CHECK(lt(a, b));
        b.rank = 5;
        CHECK(lt(b, a));
    }
    // 11. Strict weak order over a mixed set: irreflexive, asymmetric, and a stable sort is deterministic.
    {
        std::vector<Key> v;
        for (int i = 0; i < 40; ++i)
        {
            Key k = mk(i + 1, (i * 7) % 13);
            k.tier = (i % 4) - 1;
            k.blocked = i % 11 == 0;
            k.kept = i % 9 == 0;
            k.book = i % 5 == 0 ? i % 3 : -1;
            k.band = i % 2 == 0;
            k.cost = (i * 31) % 17;
            k.distance = (i * 13) % 29;
            k.minutesLeft = (i * 5) % 7;
            v.push_back(k);
        }
        for (const Key& a : v)
        {
            CHECK(!lt(a, a));
            for (const Key& b : v)
            {
                CHECK(!(lt(a, b) && lt(b, a)));
            }
        }
        std::stable_sort(v.begin(), v.end(), [](const Key& a, const Key& b) { return lt(a, b); });
        CHECK(!v.empty() && !v.front().blocked);
        CHECK(v.back().blocked);
    }
    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::puts("quest_order_test: all passed");
    return 0;
}

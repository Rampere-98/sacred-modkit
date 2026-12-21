// Characterization tests for QuestBook::before (src/game/quest_order_rules.h), the comparator questTarget sorts the
// quest book with. Build: g++ -std=c++20 -Isrc/game tests/quest_order_test.cpp -o quest_order_test && ./quest_order_test
#include "quest_order_rules.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

using namespace QuestBook;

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
    // 12. firstDifference names the criterion that decides, one case per criterion, in before()'s order.
    {
        auto why = [](const Key& a, const Key& b, int force = 0) {
            return std::string(firstDifference(a, b, force, kCount));
        };
        Key a = mk(1, 5), b = mk(2, 5);
        CHECK(why(a, a) == "equal");

        b = a;
        b.number = 2;
        b.blocked = true;
        CHECK(why(a, b) == "blocked");

        b = a;
        b.number = 2;
        CHECK(why(a, b, 2) == "forced");

        b = a;
        b.number = 2;
        b.tier = a.tier + 1;
        CHECK(why(a, b) == "tier");

        b = a;
        b.number = 2;
        b.kept = true;
        CHECK(why(a, b) == "kept");
        b.rank = kCount + 1;   // kept but past the list: not kept first, so the rank decides
        CHECK(why(a, b) == "rank");

        a = mk(1, 5);
        b = a;
        b.number = 2;
        a.tier = b.tier = 2;
        b.minutesLeft = a.minutesLeft + 3;
        CHECK(why(a, b) == "deadline");
        a.tier = b.tier = 1;   // the minutes count only in tier 2
        CHECK(why(a, b) != "deadline");

        a = mk(1, 5);
        b = a;
        b.number = 2;
        a.book = 3;
        b.book = -1;
        CHECK(why(a, b) == "book-taken");
        b.book = 4;
        CHECK(why(a, b) == "book-order");

        a = mk(1, 5);
        b = a;
        b.number = 2;
        a.band = true;
        b.band = false;
        CHECK(why(a, b) == "band");
        b.band = true;
        b.cost = a.cost + 1;
        CHECK(why(a, b) == "cost");

        a = mk(1, 5);
        b = mk(2, 6);
        CHECK(why(a, b) == "rank");

        b = a;
        b.number = 2;
        b.distance = a.distance + 1;
        CHECK(why(a, b) == "distance");

        // blocked wins over tier
        b = a;
        b.number = 2;
        b.blocked = true;
        b.tier = a.tier + 1;
        CHECK(why(a, b) == "blocked");

        // Symmetry, and agreement with before() over a grid: it decides either way exactly when the name is not "equal".
        std::vector<Key> ks;
        for (int i = 0; i < 60; ++i)
        {
            Key k = mk(i + 1, (i * 7) % 11 + (i % 9 == 0 ? kCount : 0));
            k.blocked = i % 13 == 0;
            k.tier = (i % 4) - 1;
            k.kept = i % 5 == 0;
            k.minutesLeft = (i * 5) % 7;
            k.book = i % 3 == 0 ? -1 : (i * 11) % 8;
            k.band = i % 2 == 0;
            k.cost = (i * 31) % 17;
            k.distance = (i * 13) % 29;
            ks.push_back(k);
        }
        for (const Key& x : ks)
        {
            for (const Key& y : ks)
            {
                CHECK(why(x, y) == why(y, x));
                CHECK((lt(x, y) || lt(y, x)) == (why(x, y) != "equal"));
            }
        }
    }
    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::puts("quest_order_test: all passed");
    return 0;
}

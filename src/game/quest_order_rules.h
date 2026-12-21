#pragma once
// The quest book's ordering, pure (no game memory): the comparator questTarget sorts g_questBook with.
// Kept apart so it can be tested in CI (g++, tests/quest_order_test.cpp); auto_attack.cpp builds a Key per goal.

namespace QuestBook
{
    struct Key
    {
        bool blocked = false;       // no way to it for now
        int number = 0;             // the quest's number
        int tier = 0;               // 2 a deadline running, 1 before it is lost, 0 normal, -1 last
        bool kept = false;          // the goal followed until now
        int rank = 0;               // place in the campaign's order (kOrderCount + n if not in the list)
        int minutesLeft = -1;       // game minutes to the deadline, -1 none
        int book = -1;              // place in the quest book, -1 none
        bool band = false;          // in the hero's level band and not chained after an undone quest
        double cost = 0.0;          // band only: tiles of way + 15 a place after the band's first
        double distance = 0.0;
    };

    // Strict weak order: true when a goes before b.
    inline bool before(const Key& a, const Key& b, int forceQuest, int orderCount)
    {
        if (a.blocked != b.blocked)
        {
            return !a.blocked;
        }
        if (forceQuest > 0 && (a.number == forceQuest) != (b.number == forceQuest))
        {
            return a.number == forceQuest;
        }
        if (a.tier != b.tier)
        {
            return a.tier > b.tier;
        }
        // A goal skipped (its rank after the list) is not kept first, though followed.
        const bool ak = a.kept && a.rank <= orderCount, bk = b.kept && b.rank <= orderCount;
        if (ak != bk)
        {
            return ak;
        }
        if (a.tier == 2 && a.minutesLeft != b.minutesLeft)
        {
            return a.minutesLeft < b.minutesLeft;
        }
        if ((a.book >= 0) != (b.book >= 0))
        {
            return a.book >= 0;
        }
        if (a.book >= 0 && a.book != b.book)
        {
            return a.book < b.book;
        }
        if (a.band != b.band)
        {
            return a.band;
        }
        if (a.band && a.cost != b.cost)
        {
            return a.cost < b.cost;
        }
        if (a.rank != b.rank)
        {
            return a.rank < b.rank;
        }
        return a.distance < b.distance;
    }

    // Name of the first criterion that decides between a and b, in the same order as before(). "equal" means before()
    // is false both ways. Telemetry only (the `goal change:` log line); if before() changes, change this too: the grid
    // case of tests/quest_order_test.cpp checks the two agree.
    inline const char* firstDifference(const Key& a, const Key& b, int forceQuest, int orderCount)
    {
        if (a.blocked != b.blocked)
        {
            return "blocked";
        }
        if (forceQuest > 0 && (a.number == forceQuest) != (b.number == forceQuest))
        {
            return "forced";
        }
        if (a.tier != b.tier)
        {
            return "tier";
        }
        const bool ak = a.kept && a.rank <= orderCount, bk = b.kept && b.rank <= orderCount;
        if (ak != bk)
        {
            return "kept";
        }
        if (a.tier == 2 && a.minutesLeft != b.minutesLeft)
        {
            return "deadline";
        }
        if ((a.book >= 0) != (b.book >= 0))
        {
            return "book-taken";
        }
        if (a.book >= 0 && a.book != b.book)
        {
            return "book-order";
        }
        if (a.band != b.band)
        {
            return "band";
        }
        if (a.band && a.cost != b.cost)
        {
            return "cost";
        }
        if (a.rank != b.rank)
        {
            return "rank";
        }
        if (a.distance != b.distance)
        {
            return "distance";
        }
        return "equal";
    }
}

// Characterization tests for InteriorGeom (src/game/interior_geom.h), the pure door geometry of RouteNet
// (sameInterior, insideAtDoor, insideOf). Cases: boxes that overlap (the 2e721c28 risk of sameInterior), a landing
// inside the box (not a way out), boundaries (inclusive boxes, cheb <= r), doors without a box.
// Build: g++ -std=c++20 -Isrc/game tests/interior_geom_test.cpp -o interior_geom_test && ./interior_geom_test
#include "interior_geom.h"

#include <cstdio>
#include <cstdlib>

using namespace InteriorGeom;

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

static Door door(int x0, int y0, int x1, int y1, int fromX, int fromY, int toX, int toY, bool box = true)
{
    Door d;
    d.box = box;
    d.landings = true;
    d.x0 = x0, d.y0 = y0, d.x1 = x1, d.y1 = y1;
    d.fromX = fromX, d.fromY = fromY, d.toX = toX, d.toY = toY;
    return d;
}

int main()
{
    // House A: box 100..110 x 100..110, entered from outside at (95, 105), landing inside at (102, 105).
    const std::vector<Door> one = {door(100, 100, 110, 110, 95, 105, 102, 105)};

    // sameInterior: both points in the box, inclusive edges.
    CHECK(sameInterior(one, 100, 100, 110, 110));
    CHECK(sameInterior(one, 105, 105, 105, 105));
    CHECK(!sameInterior(one, 105, 105, 111, 105)); // one point just outside
    CHECK(!sameInterior(one, 99, 105, 105, 105));
    CHECK(!sameInterior({}, 105, 105, 105, 105));  // no doors, no interior

    // Overlapping boxes: A (100..110) and B (108..120). A in A only and B in B only: not the same interior.
    const std::vector<Door> two = {door(100, 100, 110, 110, 95, 105, 102, 105), door(108, 100, 120, 110, 125, 105, 118, 105)};
    CHECK(!sameInterior(two, 101, 105, 119, 105));
    CHECK(sameInterior(two, 109, 105, 119, 105)); // 109 is in both boxes: B holds both
    CHECK(sameInterior(two, 101, 105, 109, 105)); // A holds both

    // A door without a box never counts.
    const std::vector<Door> nobox = {door(100, 100, 110, 110, 95, 105, 102, 105, false)};
    CHECK(!sameInterior(nobox, 105, 105, 105, 105));
    CHECK(!insideAtDoor(nobox, 105, 105, 95, 105, nullptr, nullptr, 6));
    CHECK(!insideOf(nobox, 102, 105, 105, 105));

    // insideAtDoor: hero in the box, goal within r tiles of the outside landing, landing outside the box.
    int cx = -1, cy = -1;
    CHECK(insideAtDoor(one, 105, 105, 93, 105, &cx, &cy, 6));
    CHECK(cx == 105 && cy == 105); // the box's centre
    CHECK(insideAtDoor(one, 105, 105, 101, 105, nullptr, nullptr, 6)); // cheb 6 from (95,105): boundary, null centre ok
    CHECK(!insideAtDoor(one, 105, 105, 102, 105, nullptr, nullptr, 6)); // cheb 7: too far
    CHECK(!insideAtDoor(one, 90, 105, 93, 105, nullptr, nullptr, 6));   // hero outside the box

    // A door whose outside landing is itself inside the box is not a way out of the house.
    const std::vector<Door> loop = {door(100, 100, 110, 110, 104, 105, 102, 105)};
    CHECK(!insideAtDoor(loop, 105, 105, 104, 105, nullptr, nullptr, 6));

    // With two houses the matching door is found even when it is not the first.
    const std::vector<Door> houses = {door(200, 200, 210, 210, 195, 205, 202, 205), door(100, 100, 110, 110, 95, 105, 102, 105)};
    CHECK(insideAtDoor(houses, 105, 105, 93, 105, &cx, &cy, 6));
    CHECK(cx == 105 && cy == 105);

    // insideOf: the inside landing within 6 tiles (cheb) of the given landing, the point in the box.
    CHECK(insideOf(one, 102, 105, 105, 105));
    CHECK(insideOf(one, 108, 105, 105, 105));   // cheb 6 from (102,105)
    CHECK(!insideOf(one, 109, 105, 105, 105));  // cheb 7
    CHECK(!insideOf(one, 102, 105, 120, 105));  // point outside the box

    // nearLanding: either landing within r (cheb, inclusive); doors without real landings never count.
    CHECK(nearLanding(one, 95, 105, 0));        // the outside landing itself
    CHECK(nearLanding(one, 90, 105, 5));        // cheb 5 from the outside one
    CHECK(!nearLanding(one, 89, 105, 5));       // cheb 6
    CHECK(nearLanding(one, 105, 105, 3));       // cheb 3 from the inside landing (102,105)
    CHECK(!nearLanding(one, 150, 150, 8));
    CHECK(!nearLanding({}, 95, 105, 8));
    {
        Door bad = door(0, 0, 0, 0, 0, 0, 0, 0, false);
        bad.landings = false;                   // invalid node indices: its (0,0) places are not real
        CHECK(!nearLanding({bad}, 0, 0, 8));
    }

    // stepFor: a cave's trigger first; else the anchor nearest the hero; else the landing.
    {
        int sx = 0, sy = 0;
        stepFor(50, 50, 40, 50, nullptr, {}, sx, sy);
        CHECK(sx == 50 && sy == 50);
        stepFor(50, 50, 40, 50, nullptr, {{55, 50}, {45, 50}}, sx, sy);
        CHECK(sx == 45 && sy == 50);            // the hero's side
        stepFor(50, 50, 60, 50, nullptr, {{55, 50}, {45, 50}}, sx, sy);
        CHECK(sx == 55 && sy == 50);
        const std::pair<int, int> trigger{58, 47};
        stepFor(50, 50, 40, 50, &trigger, {{45, 50}}, sx, sy);
        CHECK(sx == 58 && sy == 47);            // the cave's zone beats the anchors
        stepFor(50, 50, 50, 50, nullptr, {{52, 50}, {48, 50}}, sx, sy);
        CHECK(sx == 52 && sy == 50);            // a tie keeps the first
    }

    // landingsToAvoid: Tyr_MH_1 (A5 18-12): outside landing 1168,3120, inside landing 4673,5110, box 4622..4673 x 5075..5115.
    {
        const std::vector<Door> ds{door(4622, 5075, 4673, 5115, 1168, 3120, 4673, 5110),
                                   door(4622, 5075, 4673, 5115, 1168, 3120, 4673, 5110), // the same house's second door end
                                   door(100, 100, 110, 110, 500, 500, 105, 105, false)};  // no box: never avoided
        const auto farGoal = landingsToAvoid(ds, 327, 2406);          // the far goal of the loop
        CHECK(farGoal.size() == 1 && farGoal[0].first == 1168 && farGoal[0].second == 3120); // deduplicated, boxless ignored
        CHECK(landingsToAvoid(ds, 4674, 5110).empty());             // the goal inside the house: the door is the way
        CHECK(landingsToAvoid(ds, 4678, 5110).empty());             // within 6 of the inside landing
        CHECK(landingsToAvoid(ds, 1170, 3122).empty());             // the goal at the house's front (landing within 3)
        CHECK(landingsToAvoid(ds, 1172, 3120).size() == 1);         // 4 tiles from the landing: still avoided
        CHECK(landingsToAvoid({}, 0, 0).empty());
        Door noLand = door(0, 0, 10, 10, 50, 50, 5, 5);
        noLand.landings = false;
        CHECK(landingsToAvoid({noLand}, 300, 300).empty());         // net indices invalid: nothing to avoid
        CHECK(landingsToAvoid(ds, 327, 2406, 1000, 3000, 1300, 3200).size() == 1);   // its landing inside the route's box
        CHECK(landingsToAvoid(ds, 327, 2406, 0, 0, 1000, 1000).empty());             // outside the box: not asked for
        CHECK(landingsToAvoid(ds, 327, 2406, 1169, 3000, 1300, 3200).empty());       // the box edge is inclusive: 1168 out
    }

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("interior_geom_test: all checks passed\n");
    return EXIT_SUCCESS;
}

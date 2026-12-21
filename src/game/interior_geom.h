#pragma once
// The pure geometry of RouteNet's doors (route_net.cpp): which interior box holds a point, whether two points share
// an interior, whether the hero is inside the house whose door a goal stands at. No globals, no lock, no file: the
// doors come in as a vector, so it is unit-tested outside the game (tests/interior_geom_test.cpp, CI "unit-tests").
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

namespace InteriorGeom
{
    // A door of the net, one way: from the outside landing (fromX, fromY) to the inside one (toX, toY); `box` is the
    // interior's walkable part x0..x1, y0..y1 (by the world files).
    struct Door
    {
        bool box = false;
        bool landings = false;      // from/to hold real nodes' places (the net's indices were valid)
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        int fromX = 0, fromY = 0, toX = 0, toY = 0;
    };

    inline int cheb(int ax, int ay, int bx, int by)
    {
        return std::max(std::abs(ax - bx), std::abs(ay - by));
    }

    inline bool inBox(const Door& d, int x, int y)
    {
        return x >= d.x0 && x <= d.x1 && y >= d.y0 && y <= d.y1;
    }

    // A point inside the interior of a door whose inside landing is within 6 tiles of (landX, landY).
    inline bool insideOf(const std::vector<Door>& doors, int landX, int landY, int x, int y)
    {
        for (const Door& d : doors)
        {
            if (d.box && cheb(d.toX, d.toY, landX, landY) <= 6 && inBox(d, x, y))
            {
                return true;
            }
        }
        return false;
    }

    // Both points in the box of one door. Boxes may overlap: any door whose box holds both is enough.
    inline bool sameInterior(const std::vector<Door>& doors, int ax, int ay, int bx, int by)
    {
        for (const Door& d : doors)
        {
            if (d.box && inBox(d, ax, ay) && inBox(d, bx, by))
            {
                return true;
            }
        }
        return false;
    }

    // The hero inside the box of a door whose outside landing is within r tiles of the goal, with that landing
    // itself outside the box: the way out of the house is that door. On true, (cx, cy) is the box's centre.
    inline bool insideAtDoor(const std::vector<Door>& doors, int heroX, int heroY, int goalX, int goalY, int* cx,
                             int* cy, int r)
    {
        for (const Door& d : doors)
        {
            if (d.box && cheb(d.fromX, d.fromY, goalX, goalY) <= r && inBox(d, heroX, heroY) &&
                !inBox(d, d.fromX, d.fromY))
            {
                if (cx && cy)
                {
                    *cx = (d.x0 + d.x1) / 2;
                    *cy = (d.y0 + d.y1) / 2;
                }
                return true;
            }
        }
        return false;
    }

    // Any door with a landing (outside or inside) within r tiles of (x, y).
    inline bool nearLanding(const std::vector<Door>& doors, int x, int y, int r)
    {
        for (const Door& d : doors)
        {
            if (d.landings && (cheb(d.fromX, d.fromY, x, y) <= r || cheb(d.toX, d.toY, x, y) <= r))
            {
                return true;
            }
        }
        return false;
    }

    // The outside landings whose doors a walk must not step on: every door with a box that does NOT hold the goal
    // (neither inside the box nor within 6 tiles of its inside landing) and whose outside landing is not within 3
    // tiles of the goal (a goal at the house's front is walked up to). A far goal's walk by the agent's own map ended
    // at the net's edge node `fuera:Tyr_MH_1` 2 tiles from the house's door, and the straight line west crossed it:
    // in, «shut in, the quest outside», out, again, 59 times in 22 min (A5 18-12, docs/Atascos-2026-12-16.md §8.1).
    // The caller turns each landing into the door's step tile (RouteNet::doorStep) and marks that one tile blocked in
    // the route's box, keeping any tile within 1 of the hero or of the walk's start so it can leave.
    // Only landings inside the box boxX0..boxX1 x boxY0..boxY1 (the route's, widened by the caller): the world has
    // hundreds of doors and a route sees a few.
    inline std::vector<std::pair<int, int>> landingsToAvoid(const std::vector<Door>& doors, int goalX, int goalY,
                                                            int boxX0 = INT_MIN, int boxY0 = INT_MIN,
                                                            int boxX1 = INT_MAX, int boxY1 = INT_MAX)
    {
        std::vector<std::pair<int, int>> out;
        for (const Door& d : doors)
        {
            if (d.fromX < boxX0 || d.fromX > boxX1 || d.fromY < boxY0 || d.fromY > boxY1 || !d.box || !d.landings || inBox(d, goalX, goalY) || cheb(d.toX, d.toY, goalX, goalY) <= 6 ||
                cheb(d.fromX, d.fromY, goalX, goalY) <= 3)
            {
                continue;
            }
            const std::pair<int, int> p{d.fromX, d.fromY};
            if (std::find(out.begin(), out.end(), p) == out.end())
            {
                out.push_back(p);
            }
        }
        return out;
    }

    // Where to step to go through the door landing at (landX, landY): the cave's trigger zone if the script has one
    // near it; else the stair anchor nearest the hero; else the landing itself.
    inline void stepFor(int landX, int landY, int heroX, int heroY, const std::pair<int, int>* cave,
                        const std::vector<std::pair<int, int>>& anchors, int& stepX, int& stepY)
    {
        stepX = landX;
        stepY = landY;
        if (cave)
        {
            stepX = cave->first;
            stepY = cave->second;
            return;
        }
        double best = 1e18;
        for (const auto& [ax, ay] : anchors)
        {
            const double d = std::hypot(ax - heroX, ay - heroY);
            if (d < best)
            {
                best = d;
                stepX = ax;
                stepY = ay;
            }
        }
    }
} // namespace InteriorGeom

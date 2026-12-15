#pragma once
// The pure geometry of RouteNet's doors (route_net.cpp): which interior box holds a point, whether two points share
// an interior, whether the hero is inside the house whose door a goal stands at. No globals, no lock, no file: the
// doors come in as a vector, so it is unit-tested outside the game (tests/interior_geom_test.cpp, CI "unit-tests").
#include <algorithm>
#include <cstdlib>
#include <vector>

namespace InteriorGeom
{
    // A door of the net, one way: from the outside landing (fromX, fromY) to the inside one (toX, toY); `box` is the
    // interior's walkable part x0..x1, y0..y1 (by the world files).
    struct Door
    {
        bool box = false;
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
} // namespace InteriorGeom

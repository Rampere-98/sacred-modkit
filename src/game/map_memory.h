#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// What the hero has seen of the world, for the auto attack's roaming: the map in cells of a few tiles, per layer (the
// surface, each dungeon and interior has its own), each with how often the hero was there and how often a walk into it
// got nowhere (water, walls), and the color of its ground. Roaming heads for the cells least seen that are not known to be blocked, so it covers
// new ground instead of wandering at random. Kept in SacredBild-map.txt beside the game.
namespace MapMemory
{
    // The hero at world position (x, y) on `layer` (cObject +0x1C/+0x20, the creature's +0x24).
    void visit(int layer, int32_t x, int32_t y);
    // A walk toward (x, y) got the hero no further.
    void blocked(int layer, int32_t x, int32_t y);
    // A route over what the map knows, tile by tile from (fromX, fromY) to (toX, toY) on `layer`: walked and
    // walkable tiles cheap, never seen ones dearer (they may be anything), unwalkable ones never. Empty and false
    // when there is none or the ends lie too far apart for one search (~1000 tiles).
    bool route(int layer, int fromX, int fromY, int toX, int toY, std::vector<std::pair<int, int>>& out);
    // The same over a wider box around both ends (margins 120 then 240 tiles), for a walk the narrow one found no
    // way for because the way round leaves it (A8, 2026-11-16: 73 tiles as the crow flies, 590 round the mountains).
    bool routeWide(int layer, int fromX, int fromY, int toX, int toY, std::vector<std::pair<int, int>>& out);
    // `maxMs`: given up (none found) so long after the call, the wait for the map and the box's making counted.
    bool routeWithin(int layer, int fromX, int fromY, int toX, int toY, int margin, std::vector<std::pair<int, int>>& out,
                     uint32_t maxMs = 0xFFFFFFFFu);
    // routeWithin's search. avoidDoors: on the surface, not over the door of a house that is not the goal's (the step
    // tiles of RouteNet::landingsToAvoid are closed); `avoided` is set when one was, so a failed search is worth
    // repeating without. Not for other callers: routeWithin tries with, then without.
    bool routeWithinImpl(int layer, int fromX, int fromY, int toX, int toY, int margin,
                         std::vector<std::pair<int, int>>& out, uint32_t maxMs, bool avoidDoors, bool* avoided);
    // routeWide on a low thread (A2, 2026-11-16: one on the frame's thread froze the game 39.6 s): true with the route
    // once one worked out for this goal (within 4 tiles) from near this start (12 tiles) is under a minute old; false
    // meanwhile, a search started if none runs.
    bool routeWideAsync(int layer, int fromX, int fromY, int toX, int toY, std::vector<std::pair<int, int>>& out);
    // The tile nearest (x, y) on `layer`, within `radius`, known to be walkable (walked or by the tile test, by this copy
    // or in the shared map): the end of a route to a goal one cannot stand on (a quest giver in a house's wall).
    bool nearestWalkable(int layer, int x, int y, int radius, int& outX, int& outY);
    // A door seen (the player, 2026-11-11: «ten cuidado con las puertas, es importante que existan»; a script-held
    // door clicked again and again once kept the Daemon shut in 18 min): one that opens (or is open) is a way through
    // for routes, its tile and those around it; one held shut by a script or a key is a wall there, whatever the world
    // files say of its doorway.
    void noteDoor(int layer, int tileX, int tileY, bool opens);
    // A door's state as seen (open or shut): seen open after shut, the squares around marked not walkable by the
    // tile test are tested again.
    void doorState(int layer, int tileX, int tileY, bool open);
    // A goal indoors on this layer (a house's floor shut in by its walls, read from the game's tile data): the door
    // to go in by, the one on the way from the hero (the player, 2026-11-13: «el agente tiene que saber que va a
    // entrar en el interior y necesita entrar por algún lado; buscamos una puerta en la dirección del interior»).
    // False when the goal is not shut in, the hero is already inside, or no door of it is known.
    // `noGateBlock`, when given, gets the building tiles of the block the goal lies in when that block has no door
    // known (the false return for that reason alone: a diagnostic, nothing else changes); untouched otherwise.
    bool doorInto(int layer, int goalX, int goalY, int heroX, int heroY, int& doorX, int& doorY, int* noGateBlock = nullptr);
    // The doors that open, known on `layer` within the box [x0, x1) x [y0, y1): their tiles.
    std::vector<std::pair<int, int>> doorsThatOpen(int layer, int x0, int y0, int x1, int y1);
    // The walk's length in tiles along a route (the player, 2026-11-11: «la distancia de la ruta entera», not the
    // straight line), worked out on a thread of its own and kept two minutes for ends within 4 tiles: -1 while it is
    // being worked out, -2 with no route (too far apart for one search, or none over what is known).
    float routeTiles(int layer, int fromX, int fromY, int toX, int toY);
    // How little worth going to: the more seen and blocked, the higher.
    float cost(int layer, int32_t x, int32_t y);
    // Cells known, and of them on `layer`.
    int cells();
    int cellsOn(int layer);
    // The ground's color is wanted for the cell at world (x, y) on `layer`, the hero standing there at screen (sx, sy)
    // (back buffer pixels): sampled after the next world render, around its feet. Only for cells still without one.
    void wantGround(int layer, int32_t x, int32_t y, float sx, float sy);
    // Right after the world is drawn (before the UI), on the render thread.
    void afterWorld();
    // Its ModKit menu section: the explored map around the hero, a square per cell in the ground's color, blocked
    // ones left clear, unexplored ones black (dark ground is lifted above black so it still reads as explored).
    // Starts reading the map file on a thread of its own (once; install() calls it too).
    void preload();
    void install();

    // The menus' switches: the radar on the screen's side, the enemies seen and the quests on the map.
    bool& hudShown();
    bool& foesShown();
    bool& questsShown();
    void setHero(int layer, int32_t x, int32_t y);

    // The radar: what the agent sees now (world positions), and where it is heading (none: `route` false).
    // Enemies, the one aimed at, hirelings; loot on the ground, chests and the like, the map's usable fixed things
    // (magic hiding places, wells, gold).
    // Heard: an enemy the hero does not see (docs/Sentidos.md): a ring about where it sounds, no more.
    enum class Blip : uint8_t { Enemy, Target, Hireling, Item, Chest, Hiding, Heard };
    void beginRadar();
    void addBlip(Blip kind, int32_t x, int32_t y);
    void endRadar();
    void setRoute(bool route, int32_t x = 0, int32_t y = 0);

    // Quests on the map, as the game shows them over the heads: "?!" a quest to take, "!" one to report, "?" the others
    // with a quest icon; yellow when the game has it for the hero now, white when not yet. A ring: a quest's target
    // from the journal (yellow the one the agent goes for), at the rim when off the radar.
    enum class Glyph : uint8_t { Offer, Report, Other, Target };
    struct QuestMark
    {
        Glyph glyph;
        bool yellow;
        uint8_t layer;
        int32_t x, y;   // world
    };
    void setQuestMarks(std::vector<QuestMark> marks);

    // What the agent found, kept on its map with a symbol: a merchant (a shop opened there), a way into another layer
    // (door, stairs, cave: both ends), a portal (a jump on the same layer: both ends), a town's storage chest (cChest3D
    // TYPE_OBJECT_CHEST_STATIC 0x1450: every one opens the hero's same storage, Manolito block BH).
    enum class Mark : uint8_t { Merchant, Entrance, Portal, Storage, Count };
    void mark(Mark kind, int layer, int32_t x, int32_t y);
    // The ways in or out and portal ends found on `layer` within `radius` tiles of tile (tx, ty), as tiles: the ways
    // out of a shut-in area (Whereabouts) the agent can try.
    std::vector<std::pair<int, int>> waysOut(int layer, int tx, int ty, int radius, bool entrancesOnly = false);
    // The merchants whose shop the agent opened, kept on its map (the game's own list holds only the ones it has loaded
    // around the hero): their tiles on `layer` within `radius` tiles of tile (tx, ty).
    std::vector<std::pair<int, int>> merchantsNear(int layer, int tx, int ty, int radius);
    // An enemy of kind `type` (its name) met at world (x, y) on `layer`: the encyclopedia drawn on the map, a symbol per
    // kind and place (places of a kind a few squares apart count once), colored by how hard the kind hits, with
    // filters in the menu.
    void sighting(uint32_t type, const std::string& name, int layer, int32_t x, int32_t y);
    // A game loaded: the hero's next position is no jump.
    void forgetHero();

    // Writes the file if something changed (at most every `minMs`).
    void save(uint32_t now, uint32_t minMs);
    // The agent's periodic save: 15 min (docs/Estudio-rutas.md §3: the map file is 44-138 MB of text, all of it
    // copied under the lock and written again each time; every 5 min was 8 copies × 44 MB). Leaving the game saves now.
    inline constexpr uint32_t kSaveEveryMs = 900000;
}

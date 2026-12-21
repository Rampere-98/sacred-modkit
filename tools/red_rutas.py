"""The agents' shared map and route net, worked out away from the game (no big search live: 2026-11-11, eight copies
at 100 % CPU).

  comun  SacredA1..A8's SacredBild-map2.txt -> SacredBild-mapa-comun.bin: per tile what routes need (walkable, wall,
         shut gate, shut by the tile test alone), the union of what every copy saw. The game reads it beside its own map
         (MapMemory, read only); each copy keeps writing its own map2.txt, so none overwrites another's.
  red    the shared map + towns (Pueblos.tsv), services (Servicios.tsv), the copies' landmarks (entrances, portals,
         merchants, storage) and way points -> SacredBild-red.txt: nodes and the ways between them, each with its
         points every few tiles, walked over known walkable tiles only. With --defpos (and --mundo), the game's
         doors too: a node at each landing and "P from to cost suffix box" lines, one way each (the step through
         the door, found live beside the landing); a loader that knows only N and W skips them.
  consulta  a trip as the agent makes it live (nearest nodes, the net between them), to check a net before installing.

Writes where --salida says; putting the files beside the copies is installing (the coordinator's).
"""

import argparse
import heapq
import importlib.util
import os
import struct
import sys

import numpy as np

# The step classes, as MapMemory::routeWithin costs them (src/game/map_memory.cpp).
UNKNOWN, WALK, WALL, GATE, SCAN_SHUT = 0, 1, 2, 3, 4
CHUNK = 32
MAGIC = b"SBMC"
VERSION = 1
WORLD_GRID, SECTOR = 100, 64   # the world's sectors per side, tiles per sector's side
DOOR_COST = 200                # a door's way in the net (tenths of a tile): the step through and the zone looked for

# Landmark kinds (MapMemory::Mark).
# Mark::Portal is a jump the hero was seen to make on one layer (mostly a cave's ends), not one of the game's portals:
# those are the 13 of Portales.tsv (the portals session, 2026-11-16).
MARK_NAMES = {0: "mercader", 1: "entrada", 2: "salto", 3: "almacen"}


def read_world(path):
    """The surface as the game's files have it (WORLD\\sectors.keyx + sectors.wldx, as src/game/world_tiles.cpp): per
    tile bit 0 walkable, bits 1-4 the ground; 0xFF no sector. 6400 x 6400, indexed [y, x]."""
    import zlib
    key = open(os.path.join(path, "sectors.keyx"), "rb").read()
    count = struct.unpack_from("<I", key, 4)[0]
    grid = np.full((WORLD_GRID * SECTOR, WORLD_GRID * SECTOR), 0xFF, dtype=np.uint8)
    wanted = 0x20 + SECTOR * SECTOR * 0x20   # only the tiles are inflated (361 sectors carry more after them)
    with open(os.path.join(path, "sectors.wldx"), "rb") as wld:
        for i in range(count):
            r = 0x100 + i * 0x300
            code = struct.unpack_from("<I", key, r + 0x20)[0]
            off, size = struct.unpack_from("<II", key, r + 0xEC)
            if code >= WORLD_GRID * WORLD_GRID or not size:
                continue
            wld.seek(off)
            try:
                d = zlib.decompressobj().decompress(wld.read(size), wanted)
            except zlib.error:
                continue
            if len(d) < wanted:
                continue
            t = np.frombuffer(d, np.uint8, SECTOR * SECTOR * 0x20, 0x20).reshape(SECTOR * SECTOR, 0x20)
            kind = t[:, 0x1F] & 0xF
            walk = ~((kind == 1) | (kind == 2) | ((t[:, 0x1E] & 8) != 0))
            sx, sy = code % WORLD_GRID, code // WORLD_GRID
            grid[sy * SECTOR:(sy + 1) * SECTOR, sx * SECTOR:(sx + 1) * SECTOR] = \
                (walk.astype(np.uint8) | ((t[:, 0x1F] >> 4) << 1)).reshape(SECTOR, SECTOR)
    return grid


def world_walk(world):
    return (world != 0xFF) & ((world & 1) == 1)


def world_road(world):
    g = (world >> 1) & 0xF
    return world_walk(world) & ((g == 0xB) | (g == 0xC) | (g == 7) | (g == 0xD))


def read_defpos(bin_dir):
    """The game's doors on the surface (src/game/teleports.cpp, bin\\TYPE_NPC_<class>\\DefPos.bin, every class merged, the
    first found wins): (suffix, inside landing, outside landing, both ways). A house's or cave's tpreinz<X> (landing
    inside) and tprausz<X> (landing outside) go both ways; tpstart_<X> -> tptarget_<X> only one (the start tile is
    the outside one)."""
    import glob
    names = {}
    for f in sorted(glob.glob(os.path.join(bin_dir, "TYPE_NPC_*", "DefPos.bin"))):
        d = open(f, "rb").read()
        i = d.find(b"\0tp")
        while 0 <= i and i + 1 + 0x48 <= len(d):
            s = i + 1
            e = d.find(b"\0", s, s + 0x40)
            if e > s:
                x, y = struct.unpack_from("<ii", d, s + 0x40)
                if 0 < x < 8192 and 0 < y < 8192:
                    names.setdefault(d[s:e].decode("latin-1"), (x, y))
            i = d.find(b"\0tp", i + 1)
    doors = []
    for name, xy in names.items():
        if name.startswith("tpreinz") and "tprausz" + name[7:] in names:
            doors.append((name[7:], xy, names["tprausz" + name[7:]], True))
        elif name.startswith("tptarget_") and "tpstart_" + name[9:] in names:
            doors.append((name[9:], xy, names["tpstart_" + name[9:]], False))
    return sorted(doors)


def kind_walkable(kind):
    k = kind & 0xF
    return (k == 1) | (k == 6) | (k == 8)


def read_map(path):
    """A copy's map2.txt: (squares as an int32 array [layer, tx, ty, visits, blocked, scan, kind], landmarks)."""
    with open(path, "rb") as f:
        data = f.read()
    lines = data.split(b"\n")
    squares, landmarks = [], []
    for line in lines:
        if not line:
            continue
        c = line[0]
        if c == 76:  # 'L'
            p = line.split()
            if len(p) == 5:
                landmarks.append((int(p[1]), int(p[2]), int(p[3]), int(p[4])))
        elif (48 <= c <= 57 or c == 45) and len(line.split()) == 10:
            squares.append(line)   # a square's 10 fields (a line cut short would shift all the others)
    del lines, data
    tokens = np.array(b" ".join(squares).split(), dtype="S8")
    del squares
    n = len(tokens) // 10
    t = tokens[: n * 10].reshape(n, 10)
    cols = [0, 1, 2, 3, 4, 7, 8]
    out = np.empty((n, len(cols)), dtype=np.int32)
    for i, c in enumerate(cols):
        out[:, i] = t[:, c].astype(np.int32)
    return out, landmarks


def merge(paths):
    """The copies' squares joined: per (layer, tx, ty) the step class. Returns (keys int64 sorted, classes uint8),
    the landmarks of all, and per copy its count."""
    keys_all, cls_all, landmarks, counts = [], [], set(), []
    for p in paths:
        sq, lm = read_map(p)
        counts.append((os.path.basename(p), len(sq)))
        landmarks.update(lm)
        layer, tx, ty, visits, blocked, scan, kind = (sq[:, i] for i in range(7))
        cls = np.zeros(len(sq), dtype=np.uint8)
        # Same order as routeWithin: walked or walkable by the tile test first, then blocked again and again, a shut
        # gate, the game's tile kind, the tile test alone.
        # Water (kind 2) is no ford for the others because one copy's hero crossed it (the stuck solver, 2026-11-16: A8, the
        # Daemon, left one visit and a tile test of "walkable" on 226 water tiles, a row across the river at y=2489, x 3171-3176;
        # the net's trip from the west bank (A2, A6, A7) went over it, 431 tiles for 116, and the heroes came to the water and
        # back, a minute a turn, for hours): water counts as walked only with 3 visits of the same copy, and the tile test
        # alone never makes it walkable.
        water = (kind & 0xF) == 2
        walk = (((visits > 0) | (scan == 1)) & ~water) | (water & (visits >= 3))
        wall = ~walk & (blocked >= 2)
        rest = ~walk & ~wall
        gate = rest & ((kind & 0xF) == 7)
        bad = rest & ~gate & (kind != 0) & ~kind_walkable(kind)
        scan_shut = rest & ~gate & ~bad & (scan == 2)
        cls[walk] = WALK
        cls[wall | bad] = WALL
        cls[gate] = GATE
        cls[scan_shut] = SCAN_SHUT
        keep = cls != UNKNOWN
        k = (layer[keep].astype(np.int64) << 32) | ((tx[keep].astype(np.int64) & 0xFFFF) << 16) | (ty[keep].astype(np.int64) & 0xFFFF)
        keys_all.append(k)
        cls_all.append(cls[keep])
        print(f"  {os.path.basename(p)}: {len(sq)} squares, {keep.sum()} with a class", file=sys.stderr)
    keys = np.concatenate(keys_all)
    cls = np.concatenate(cls_all)
    # Priority across copies: walked by one beats what another thought (as within one copy: visits first); then a
    # wall over a gate over the tile test alone.
    rank = np.array([0, 4, 3, 2, 1], dtype=np.uint8)[cls]
    order = np.lexsort((-rank.astype(np.int16), keys))
    keys, cls = keys[order], cls[order]
    first = np.ones(len(keys), dtype=bool)
    first[1:] = keys[1:] != keys[:-1]
    return keys[first], cls[first], sorted(landmarks), counts


def unpack(keys):
    layer = (keys >> 32).astype(np.int32)
    tx = ((keys >> 16) & 0xFFFF).astype(np.int16).astype(np.int32)
    ty = (keys & 0xFFFF).astype(np.int16).astype(np.int32)
    return layer, tx, ty


def write_common(path, keys, cls, copies):
    layer, tx, ty = unpack(keys)
    cx, cy = tx >> 5, ty >> 5
    ck = (layer.astype(np.int64) << 32) | ((cx.astype(np.int64) & 0xFFFF) << 16) | (cy.astype(np.int64) & 0xFFFF)
    uniq, inv = np.unique(ck, return_inverse=True)
    blocks = np.zeros((len(uniq), CHUNK * CHUNK), dtype=np.uint8)
    blocks[inv, ((ty & 31) << 5) | (tx & 31)] = cls
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(MAGIC + struct.pack("<III", VERSION, len(uniq), copies))
        for i, k in enumerate(uniq.tolist()):
            f.write(struct.pack("<BBhhH", (k >> 32) & 0xFF, 0, ((k >> 16) & 0xFFFF) - (0x10000 if (k >> 16) & 0x8000 else 0),
                                (k & 0xFFFF) - (0x10000 if k & 0x8000 else 0), 0))
            f.write(blocks[i].tobytes())
    os.replace(tmp, path)
    return len(uniq)


def read_common(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != MAGIC:
        raise SystemExit(f"{path}: not a shared map")
    version, count, copies = struct.unpack_from("<III", data, 4)
    pos = 16
    keys, cls = [], []
    sub = np.arange(CHUNK * CHUNK)
    for _ in range(count):
        layer, _, cx, cy, _ = struct.unpack_from("<BBhhH", data, pos)
        pos += 8
        b = np.frombuffer(data, dtype=np.uint8, count=CHUNK * CHUNK, offset=pos)
        pos += CHUNK * CHUNK
        nz = np.nonzero(b)[0]
        tx = cx * CHUNK + (sub[nz] & 31)
        ty = cy * CHUNK + (sub[nz] >> 5)
        keys.append((np.int64(layer) << 32) | ((tx.astype(np.int64) & 0xFFFF) << 16) | (ty.astype(np.int64) & 0xFFFF))
        cls.append(b[nz])
    keys = np.concatenate(keys)
    cls = np.concatenate(cls)
    order = np.argsort(keys)
    return keys[order], cls[order]


def cmd_comun(a):
    paths = [os.path.join(a.copias, f"SacredA{i}", "SacredBild-map2.txt") for i in range(1, 9)] if a.copias else a.mapas
    paths = [p for p in paths if os.path.exists(p)]
    keys, cls, landmarks, counts = merge(paths)
    layer, _, _ = unpack(keys)
    out = os.path.join(a.salida, "SacredBild-mapa-comun.bin")
    chunks = write_common(out, keys, cls, len(paths))
    print(f"shared map: {len(keys)} squares from {len(paths)} copies, {chunks} chunks of 1 KB ({os.path.getsize(out) // 1024} KB) -> {out}")
    for l in np.unique(layer)[:12]:
        sel = layer == l
        print(f"  layer {l}: {sel.sum()} squares, walk {np.sum(cls[sel] == WALK)}, wall {np.sum(cls[sel] == WALL)}")
    lm = os.path.join(a.salida, "SacredBild-hitos.txt")
    with open(lm, "w") as f:
        for kind, layer_, x, y in landmarks:
            f.write(f"L {kind} {layer_} {x} {y}\n")
    print(f"landmarks: {len(landmarks)} -> {lm}")


# ---------------------------------------------------------------------------------------------------------------
# The net.

STEP = {WALK: 10, GATE: 40}
DIAG = 14


class Grid:
    """One layer of the shared map as a dense array (only known walkable tiles walk)."""

    def __init__(self, keys, cls, layer):
        lay, tx, ty = unpack(keys)
        sel = lay == layer
        tx, ty, c = tx[sel], ty[sel], cls[sel]
        self.x0, self.y0 = int(tx.min()), int(ty.min())
        self.w, self.h = int(tx.max()) - self.x0 + 1, int(ty.max()) - self.y0 + 1
        self.cls = np.zeros((self.h, self.w), dtype=np.uint8)
        self.cls[ty - self.y0, tx - self.x0] = c
        self.step = np.zeros((self.h, self.w), dtype=np.int32)
        self.step[self.cls == WALK] = STEP[WALK]
        self.step[self.cls == GATE] = STEP[GATE]

    def inside(self, x, y):
        return self.x0 <= x < self.x0 + self.w and self.y0 <= y < self.y0 + self.h

    def walk(self, x, y):
        return self.inside(x, y) and self.step[y - self.y0, x - self.x0] > 0

    def snap(self, x, y, radius=12):
        """The nearest known walkable tile to (x, y) within `radius`, or None."""
        if self.walk(x, y):
            return x, y
        best = None
        for r in range(1, radius + 1):
            for dy in range(-r, r + 1):
                for dx in range(-r, r + 1):
                    if max(abs(dx), abs(dy)) == r and self.walk(x + dx, y + dy):
                        d = dx * dx + dy * dy
                        if best is None or d < best[0]:
                            best = (d, x + dx, y + dy)
            if best:
                return best[1], best[2]
        return None


def graph(grid):
    """The layer's known walkable tiles as a graph (8 neighbours, a wall's corner cut dear; a step costs the tile entered), made
    once: scipy's Dijkstra over it, the grid too large for one in Python."""
    if getattr(grid, "csr", None) is not None:
        return grid.csr
    from scipy.sparse import csr_matrix
    step = grid.step
    ok = step > 0
    idx = np.full(step.shape, -1, dtype=np.int64)
    idx[ok] = np.arange(int(ok.sum()))
    grid.idx = idx
    ys, xs = np.nonzero(ok)
    grid.cell_x, grid.cell_y = xs + grid.x0, ys + grid.y0
    rows, cols, vals = [], [], []
    h, w = step.shape
    for dx, dy, m in [(1, 0, 10), (-1, 0, 10), (0, 1, 10), (0, -1, 10), (1, 1, DIAG), (1, -1, DIAG), (-1, 1, DIAG), (-1, -1, DIAG)]:
        nx, ny = xs + dx, ys + dy
        good = (nx >= 0) & (ny >= 0) & (nx < w) & (ny < h)
        a, b, c, d = xs[good], ys[good], nx[good], ny[good]
        good = ok[d, c]
        # A diagonal past a wall's corner: walked tiles that touch only diagonally (MP_START's gate, the merged map
        # cut in two there): the step allowed, dearer the more corners are walls.
        corners = (~ok[b, c]).astype(np.float64) + (~ok[d, a]) if dx and dy else np.zeros(len(a))
        a, b, c, d, corners = a[good], b[good], c[good], d[good], corners[good]
        rows.append(idx[b, a])
        cols.append(idx[d, c])
        vals.append(step[d, c].astype(np.float64) * m / 10 * (1 + 5 * corners))
    n = int(ok.sum())
    grid.csr = csr_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), shape=(n, n))
    return grid.csr


def dijkstra(grid, sx, sy, limit, targets):
    """From (sx, sy) over the grid, up to cost `limit`: for each target tile reached, (cost, path tiles)."""
    from scipy.sparse.csgraph import dijkstra as sp_dijkstra
    g = graph(grid)
    if not grid.inside(sx, sy):
        return {}   # a door's landing placed by the world files, off the known map
    src = int(grid.idx[sy - grid.y0, sx - grid.x0])
    if src < 0:
        return {}
    dist, pred = sp_dijkstra(g, directed=True, indices=src, limit=limit, return_predecessors=True)
    out = {}
    for t, (tx, ty) in targets.items():
        if not grid.inside(tx, ty):
            continue
        v = int(grid.idx[ty - grid.y0, tx - grid.x0])
        if v < 0 or not np.isfinite(dist[v]):
            continue
        path = [v]
        while path[-1] != src:
            path.append(int(pred[path[-1]]))
        path.reverse()
        out[t] = (int(round(dist[v])), [(int(grid.cell_x[p]), int(grid.cell_y[p])) for p in path])
    return out


def thin(path, every):
    """Every `every`-th tile of a path, its ends kept."""
    pts = path[::every]
    if pts[-1] != path[-1]:
        pts.append(path[-1])
    return pts


def read_tsv(path):
    with open(path, encoding="utf-8") as f:
        head = f.readline().rstrip("\n").split("\t")
        return [dict(zip(head, line.rstrip("\n").split("\t"))) for line in f if line.strip()]


def append_world_patch(a, net_path):
    """The net's gaps filled from the WORLD files (sacred-bild/tools/red_mundo.py): the goals of --metas-mundo get a node and
    a way to the net, appended to the net just written (ids from its size on), so regenerating the net keeps the patch."""
    if not a.mundo:
        sys.exit("--metas-mundo needs --mundo (a copy's WORLD folder)")
    here = os.path.dirname(os.path.abspath(__file__))
    folder = a.red_mundo or os.path.join(here, "..", "..", "sacred-bild", "tools")
    path = os.path.join(folder, "red_mundo.py")
    if not os.path.isfile(path):
        sys.exit(f"red_mundo.py not found in {os.path.normpath(folder)} (--red-mundo)")
    spec = importlib.util.spec_from_file_location("red_mundo", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    metas = module.read_goals(a.metas_mundo)
    lines, report = module.build_patch(sys.modules[__name__], net_path, a.mundo, a.comun, metas)
    with open(net_path, "a", encoding="utf-8") as f:
        f.write("# Net patch from the WORLD files (red_mundo.py)\n")
        f.write("\n".join(lines) + "\n")
    print(f"world patch: {sum(1 for l in lines if l.startswith('N '))} nodes, {sum(1 for l in lines if l.startswith('W '))} ways appended")
    for r in report:
        print("  ", *r)


def cmd_red(a):
    keys, cls = read_common(a.comun)
    grid = Grid(keys, cls, 0)
    print(f"layer 0: {grid.w}x{grid.h} tiles from {grid.x0},{grid.y0}, {int((grid.step > 0).sum())} known walkable")
    raw = []  # (name, kind, x, y)
    if a.pueblos:
        for r in read_tsv(a.pueblos):
            raw.append((r["pueblo"], "pueblo", int(r["x_almacen"]), int(r["y_almacen"])))
    if a.servicios:
        for r in read_tsv(a.servicios):
            raw.append((r["servicio"] + ":" + r["nombre_o_posicion"], "servicio", int(r["x"]), int(r["y"])))
    if a.portales:
        # The game's surface portals (ids 0..12, Manolito block BM): where the hero lands, by the table.
        for r in read_tsv(a.portales):
            pid = int(r["id"])
            x, y = (int(v) for v in r["llegada_tabla"].strip("()").split(","))
            if pid <= 12:
                raw.append((f"portal{pid}:{r['zona_guion']}", "portal", x, y))
    if a.hitos:
        with open(a.hitos) as f:
            for line in f:
                p = line.split()
                if len(p) == 5 and p[0] == "L" and int(p[2]) == 0:
                    raw.append((MARK_NAMES.get(int(p[1]), "hito"), MARK_NAMES.get(int(p[1]), "hito"), int(p[3]), int(p[4])))
    # Way points: a known walkable tile every `paso` tiles, so any walked place has a node near.
    walk = grid.step > 0
    paso = a.paso
    for gy in range(grid.y0 + paso // 2, grid.y0 + grid.h, paso):
        for gx in range(grid.x0 + paso // 2, grid.x0 + grid.w, paso):
            ys, xs = slice(max(gy - paso // 2, grid.y0) - grid.y0, min(gy + paso // 2, grid.y0 + grid.h) - grid.y0), \
                     slice(max(gx - paso // 2, grid.x0) - grid.x0, min(gx + paso // 2, grid.x0 + grid.w) - grid.x0)
            if walk[ys, xs].sum() >= paso * paso // 8:
                raw.append(("paso", "paso", gx, gy))
    # Snapped to a known walkable tile; nodes within 6 tiles of one already kept are the same node (the first, so
    # towns and services keep their names).
    nodes = []
    unsnapped = []
    taken = {}
    for name, kind, x, y in raw:
        s = grid.snap(x, y, 16 if kind == "paso" else 24)
        if not s:
            unsnapped.append((name, x, y))
            continue
        cell = (s[0] // 6, s[1] // 6)
        if any(taken.get((cell[0] + i, cell[1] + j)) is not None and
               max(abs(nodes[taken[(cell[0] + i, cell[1] + j)]][2] - s[0]), abs(nodes[taken[(cell[0] + i, cell[1] + j)]][3] - s[1])) <= 6
               for i in (-1, 0, 1) for j in (-1, 0, 1)):
            continue
        taken[cell] = len(nodes)
        nodes.append((name, kind, s[0], s[1]))
    print(f"nodes: {len(nodes)} ({sum(1 for n in nodes if n[1] != 'paso')} named), {len(unsnapped)} with no known walkable tile near")
    # The game's doors (A5, 2026-11-17: quests 701, 901 and 202 left at 3176,1930, cave 17.2's door, its goal 4101,624
    # inside, an interior placed far off on the map that no walk reaches): a node at each landing (inside, a cave never
    # walked, placed by the world files) and a way through the door, "P from to cost suffix box" (box: the inside's
    # walkable part by the world files, x0,y0,x1,y1, for knowing a goal is in there).
    doors = []
    if a.defpos:
        world = read_world(a.mundo) if a.mundo else None
        if world is not None:
            from scipy import ndimage
            walkable = world_walk(world)
            lab, _ = ndimage.label(walkable, structure=np.ones((3, 3), dtype=bool))
            part_size = np.bincount(lab.ravel())
            part_box = ndimage.find_objects(lab)

        def place(x, y, name):
            s = grid.snap(x, y, 8)
            if not s and world is not None:
                y0_, x0_ = max(y - 8, 0), max(x - 8, 0)
                ys, xs = np.nonzero(walkable[y0_:y + 9, x0_:x + 9])
                if len(xs):
                    k = int(np.argmin((xs + x0_ - x) ** 2 + (ys + y0_ - y) ** 2))
                    s = (int(xs[k] + x0_), int(ys[k] + y0_))
            if not s:
                return None, None
            for k, n in enumerate(nodes):
                if max(abs(n[2] - s[0]), abs(n[3] - s[1])) <= 6:
                    return k, s
            nodes.append((name, "puerta", s[0], s[1]))
            return len(nodes) - 1, s

        placed = 0
        for suffix, (ix, iy), (ox, oy), both in read_defpos(a.defpos):
            vi, si = place(ix, iy, "dentro:" + suffix)
            vo, so = place(ox, oy, "fuera:" + suffix)
            if vi is None or vo is None or vi == vo:
                continue
            box = "-"
            if world is not None:
                p = lab[si[1], si[0]]
                if p and part_size[p] < 200000:   # an interior, not the open land
                    sl = part_box[p - 1]
                    box = f"{sl[1].start},{sl[0].start},{sl[1].stop - 1},{sl[0].stop - 1}"
            doors.append((vo, vi, suffix, box))
            if both:
                doors.append((vi, vo, suffix, box))
            placed += 1
        print(f"doors: {placed} placed ({len(doors)} ways through), {len(nodes)} nodes now")
    # Ways: from each node to the others within `radio` tiles, along known walkable tiles; the k cheapest kept per
    # node (both ways count).
    pos = np.array([(n[2], n[3]) for n in nodes])
    edges = {}
    corner_ways = set()   # ways past a wall's corner, which the live grid (no corner cut) may not walk
    for i, (name, kind, x, y) in enumerate(nodes):
        d = np.max(np.abs(pos - (x, y)), axis=1)
        near = [j for j in np.argsort(d) if j != i and d[j] <= a.radio][: a.vecinos * 2]
        if not near:
            continue
        found = dijkstra(grid, x, y, a.radio * 18, {j: (nodes[j][2], nodes[j][3]) for j in near})
        best = sorted(found.items(), key=lambda kv: kv[1][0])[: a.vecinos]
        for j, (c, path) in best:
            k = (min(i, j), max(i, j))
            if k not in edges or edges[k][0] > c:
                cuts = sum(1 for (x1, y1), (x2, y2) in zip(path, path[1:])
                           if x1 != x2 and y1 != y2 and (not grid.walk(x2, y1) or not grid.walk(x1, y2)))
                if cuts:
                    corner_ways.add(k)
                else:
                    corner_ways.discard(k)
                pts = thin(path, a.cada)
                if i > j:
                    pts.reverse()
                edges[k] = (c, pts)
        if i % 200 == 0:
            print(f"  {i}/{len(nodes)} nodes, {len(edges)} ways", file=sys.stderr)
    # Ways that pass by another node's tile are kept: the live search costs them as they are.
    deg = np.zeros(len(nodes), dtype=int)
    for i, j in edges:
        deg[i] += 1
        deg[j] += 1
    for i, j, _, _ in doors:
        deg[i] += 1
        deg[j] += 1
    out = os.path.join(a.salida, "SacredBild-red.txt")
    tmp = out + ".tmp"
    # Nodes with no way are left out (renumbered: the game wants ids 0, 1, 2...). Live, every node near an end costs one
    # of the few stretch searches and may be kept as an end, and one with no way is a dead end (2026-11-17: Hohenwall's
    # smith and merchant, snapped to a line of 23 tiles A2 walked with nothing known around, took two of the four
    # tries near them).
    kept = [v for v in range(len(nodes)) if deg[v] > 0]
    new_id = {v: k for k, v in enumerate(kept)}
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("# SacredBild route net (tools/red_rutas.py red): N id layer x y kind name; W a b cost x,y x,y ...\n"
                "# kind portal: the game's portal (name portal<id>:zone); salto: a jump seen on one layer\n")
        for v in kept:
            name, kind, x, y = nodes[v]
            f.write(f"N {new_id[v]} 0 {x} {y} {kind} {name.replace(' ', '_')}\n")
        for (i, j), (c, pts) in sorted(edges.items(), key=lambda e: (new_id[e[0][0]], new_id[e[0][1]])):
            f.write(f"W {new_id[i]} {new_id[j]} {c} " + " ".join(f"{x},{y}" for x, y in pts) + "\n")
        # A door, one way: from a landing to the other's (the game's own jump, the zone to step on found live beside
        # the landing: Teleports::caveTriggerNear, the stairs anchors).
        for i, j, suffix, box in doors:
            f.write(f"P {new_id[i]} {new_id[j]} {DOOR_COST} {suffix.replace(' ', '_')} {box}\n")
    os.replace(tmp, out)
    # The world patch is part of the net: by default the goals of tools/data/red_metas_mundo.txt, so regenerating the net
    # with the usual command keeps it. Without --mundo (the WORLD files it is worked out from) it cannot be made.
    if not a.metas_mundo:
        default = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "red_metas_mundo.txt")
        if os.path.isfile(default):
            if a.mundo:
                a.metas_mundo = default
            else:
                print("WARNING: no --mundo: the world patch (tools/data/red_metas_mundo.txt) was NOT applied to the net")
    if a.metas_mundo:
        append_world_patch(a, out)
    # Connected parts: a net in pieces leaves trips between them to the old ways.
    parent = list(range(len(nodes)))

    def root(v):
        while parent[v] != v:
            parent[v] = parent[parent[v]]
            v = parent[v]
        return v

    for i, j in list(edges) + [(d[0], d[1]) for d in doors]:
        parent[root(i)] = root(j)
    parts = {}
    for v in range(len(nodes)):
        parts.setdefault(root(v), []).append(v)
    sizes = sorted((len(p) for p in parts.values()), reverse=True)
    print(f"net: {len(kept)} nodes, {len(edges)} ways ({int((deg == 0).sum())} nodes with none left out) -> {out}")
    print(f"  connected parts: {len(parts)}, the largest {sizes[:6]}")
    print(f"  ways past a wall's corner (a diagonal the live grid may refuse): {len(corner_ways)}"
          + (": " + ", ".join(f"{nodes[i][2]},{nodes[i][3]}-{nodes[j][2]},{nodes[j][3]}" for i, j in sorted(corner_ways)[:12]) if corner_ways else ""))
    named_alone = [nodes[v][0] for v in range(len(nodes)) if nodes[v][1] != "paso" and deg[v] == 0]
    if named_alone:
        print(f"  named nodes with no way: {', '.join(named_alone[:20])}")


# ---------------------------------------------------------------------------------------------------------------
# A trip as the game makes it (ClickWalk + RouteNet, src/game/route_net.cpp).

def read_net(path):
    nodes, adj = [], {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.split()
            if not p or p[0] == "#":
                continue
            if p[0] == "N":
                nodes.append((int(p[3]), int(p[4]), p[5], p[6] if len(p) > 6 else ""))
            elif p[0] == "W":
                i, j, c = int(p[1]), int(p[2]), int(p[3])
                pts = [tuple(map(int, q.split(","))) for q in p[4:]]
                adj.setdefault(i, []).append((j, c, pts))
                adj.setdefault(j, []).append((i, c, pts[::-1]))
            elif p[0] == "P":
                i, j, c = int(p[1]), int(p[2]), int(p[3])
                adj.setdefault(i, []).append((j, c, [nodes[i][:2], nodes[j][:2]]))
    return nodes, adj


def box_route(grid, ax, ay, bx, by, margin, unknown):
    """As MapMemory::routeWithin: a search in the box round both ends grown by `margin`, no corner cut; known walkable
    10, shut gate 40, unknown `unknown` (0: no way; the game judges those by its world files, which this script has
    not). The cost in tenths of a tile, or None."""
    x0, y0 = min(ax, bx) - margin, min(ay, by) - margin
    w, h = abs(bx - ax) + 2 * margin + 1, abs(by - ay) + 2 * margin + 1
    step = np.full((h, w), unknown, dtype=np.int32)
    known = np.zeros((h, w), dtype=bool)
    gx0, gy0 = max(x0, grid.x0), max(y0, grid.y0)
    gx1, gy1 = min(x0 + w, grid.x0 + grid.w), min(y0 + h, grid.y0 + grid.h)
    if gx1 > gx0 and gy1 > gy0:
        c = grid.cls[gy0 - grid.y0:gy1 - grid.y0, gx0 - grid.x0:gx1 - grid.x0]
        sub = step[gy0 - y0:gy1 - y0, gx0 - x0:gx1 - x0]
        sub[c != UNKNOWN] = 0
        sub[c == WALK] = 10
        sub[c == GATE] = 40
        known[gy0 - y0:gy1 - y0, gx0 - x0:gx1 - x0] = c != UNKNOWN
    world = getattr(grid, "world", None)
    if world is not None:
        # As live on the surface: a road by the world files 6 wherever not seen blocked, ground never seen 14 when the
        # files say walkable, else no way.
        wx0, wy0, wx1, wy1 = max(x0, 0), max(y0, 0), min(x0 + w, world.shape[1]), min(y0 + h, world.shape[0])
        fw = np.zeros((h, w), dtype=bool)
        fr = np.zeros((h, w), dtype=bool)
        if wx1 > wx0 and wy1 > wy0:
            part = world[wy0:wy1, wx0:wx1]
            fw[wy0 - y0:wy1 - y0, wx0 - x0:wx1 - x0] = world_walk(part)
            fr[wy0 - y0:wy1 - y0, wx0 - x0:wx1 - x0] = world_road(part)
        step[~known] = np.where(fw[~known], 14, 0)
        step[fr & (step > 0)] = 6
    step[ay - y0, ax - x0] = 10
    step[by - y0, bx - x0] = max(step[by - y0, bx - x0], 10)
    start, goal = (ay - y0) * w + (ax - x0), (by - y0) * w + (bx - x0)
    cost = {start: 0}
    heap = [(0, start)]
    while heap:
        c, cell = heapq.heappop(heap)
        if cell == goal:
            return c
        if c > cost[cell]:
            continue
        y, x = divmod(cell, w)
        for dx, dy, m in ((1, 0, 10), (-1, 0, 10), (0, 1, 10), (0, -1, 10), (1, 1, 14), (1, -1, 14), (-1, 1, 14), (-1, -1, 14)):
            nx, ny = x + dx, y + dy
            if nx < 0 or ny < 0 or nx >= w or ny >= h or not step[ny, nx] or (dx and dy and (not step[y, nx] or not step[ny, x])):
                continue
            nc = c + step[ny, nx] * m // 10
            n = ny * w + nx
            if nc < cost.get(n, 1 << 60):
                cost[n] = nc
                heapq.heappush(heap, (nc, n))
    return None


def trip(nodes, adj, grid, sx, sy, gx, gy, reach=120, tries=8, keep=4, margin=24, unknown=0):
    """The live trip (RouteNet::work): the nodes within `reach` of each end, nearest as the crow flies first, `tries`
    of them tried with a box search (`margin`), the first `keep` reached kept; the net between them (Dijkstra)."""
    pos = np.array([(n[0], n[1]) for n in nodes])

    def ends(x, y, to_node):
        d = np.max(np.abs(pos - (x, y)), axis=1)
        cand = [int(j) for j in np.argsort(d, kind="stable") if d[j] <= reach][:tries]
        out = {}
        for j in cand:
            nx, ny = nodes[j][0], nodes[j][1]
            c = box_route(grid, x, y, nx, ny, margin, unknown) if to_node else box_route(grid, nx, ny, x, y, margin, unknown)
            if c is not None:
                out[j] = c
                if len(out) >= keep:
                    break
        return out

    snapped = grid.snap(gx, gy, 16) or (gx, gy)   # as MapMemory::nearestWalkable
    a, b = ends(sx, sy, True), ends(snapped[0], snapped[1], False)
    if not a or not b:
        return None, a, b
    dist = {j: c for j, c in a.items()}
    prev = {}
    heap = [(c, j) for j, c in a.items()]
    heapq.heapify(heap)
    best = None
    while heap:
        c, v = heapq.heappop(heap)
        if c > dist.get(v, 1 << 60):
            continue
        if best and c >= best[0]:
            break
        if v in b and (not best or c + b[v] < best[0]):
            best = (c + b[v], v)
        for u, w, _ in adj.get(v, []):
            if c + w < dist.get(u, 1 << 60):
                dist[u] = c + w
                prev[u] = v
                heapq.heappush(heap, (c + w, u))
    if not best:
        return None, a, b
    chain = [best[1]]
    while chain[-1] in prev:
        chain.append(prev[chain[-1]])
    chain.reverse()
    pts = [(nodes[chain[0]][0], nodes[chain[0]][1])]
    for v, u in zip(chain, chain[1:]):
        for w_, c_, p_ in adj[v]:
            if w_ == u:
                pts.extend(p_[1:])
                break
    pts.append((gx, gy))
    return (best[0], chain, pts), a, b


def cmd_consulta(a):
    keys, cls = read_common(a.comun)
    grid = Grid(keys, cls, 0)
    if a.mundo:
        grid.world = read_world(a.mundo)
    nodes, adj = read_net(a.red)
    for q in a.viajes:
        s, g = q.split(":")
        sx, sy = map(int, s.split(","))
        gx, gy = map(int, g.split(","))
        r, ea, eb = trip(nodes, adj, grid, sx, sy, gx, gy, tries=a.intentos, margin=a.margen, unknown=a.desconocido)
        if not r:
            print(f"{sx},{sy} -> {gx},{gy}: no trip (start nodes {len(ea)}, goal nodes {len(eb)})")
            continue
        c, chain, pts = r
        print(f"{sx},{sy} -> {gx},{gy}: {c / 10:.0f} tiles by the net ({max(abs(gx - sx), abs(gy - sy))} straight), "
              f"{len(chain)} nodes: " + " > ".join(f"{nodes[v][3] or nodes[v][2]}@{nodes[v][0]},{nodes[v][1]}" for v in chain[:8])
              + (" ..." if len(chain) > 8 else ""))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("comun")
    c.add_argument("--copias", help="steamapps\\common: its SacredA1..A8")
    c.add_argument("--mapas", nargs="*", default=[], help="or the map2.txt files themselves")
    c.add_argument("--salida", required=True)
    r = sub.add_parser("red")
    r.add_argument("--comun", required=True)
    r.add_argument("--pueblos")
    r.add_argument("--servicios")
    r.add_argument("--hitos")
    r.add_argument("--portales", help="docs/Sacred/Portales.tsv: the game's portals")
    r.add_argument("--paso", type=int, default=48, help="tiles between way points")
    r.add_argument("--radio", type=int, default=110, help="how far a way from a node reaches, tiles")
    r.add_argument("--vecinos", type=int, default=8)
    r.add_argument("--cada", type=int, default=8, help="a way's point every so many tiles")
    r.add_argument("--defpos", help="the game's bin folder: its doors (TYPE_NPC_*\\DefPos.bin) as ways through")
    r.add_argument("--mundo", help="a copy's WORLD folder: the doors' landings placed where no copy walked")
    r.add_argument("--metas-mundo", help="a file of goals (x,y[:name] a line) that get a way from the WORLD files, as "
                   "sacred-bild/tools/red_mundo.py works it out (needs --mundo); appended to the net")
    r.add_argument("--red-mundo", help="the folder of red_mundo.py (default: sacred-bild/tools beside sb-almacen)")
    r.add_argument("--salida", required=True)
    q = sub.add_parser("consulta")
    q.add_argument("--mundo", help="a copy's WORLD folder: unknown tiles judged by it, as live")
    q.add_argument("--comun", required=True)
    q.add_argument("--red", required=True)
    q.add_argument("--intentos", type=int, default=8, help="nodes tried near each end (RouteNet kTry)")
    q.add_argument("--margen", type=int, default=24, help="the stretches' box margin (RouteNet kStretchMargin)")
    q.add_argument("--desconocido", type=int, default=0, help="unknown tiles' step (0 no way, 22 as the game when its files say walkable)")
    q.add_argument("viajes", nargs="+", help="x,y:x,y")
    a = ap.parse_args()
    {"comun": cmd_comun, "red": cmd_red, "consulta": cmd_consulta}[a.cmd](a)


if __name__ == "__main__":
    main()

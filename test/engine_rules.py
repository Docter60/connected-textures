"""Checks the Unity rule tiles and LDtk projects that ct writes by matching their rules the way
Unity and LDtk do on random maps, and comparing the tile each cell gets with the one it should
get (from the sheet's --json description).

Usage: python3 engine_rules.py <ct program> <test image> <other test image> <output folder>
"""
import glob
import json
import os
import random
import re
import subprocess
import sys

CT, TOP, BOTTOM, OUT = sys.argv[1:5]
os.makedirs(OUT, exist_ok=True)
random.seed(1)
SIDES = [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]  # N, NE, ... (y down)


def run(name, *args):
    command = [CT, *args, "-o", os.path.join(OUT, name + ".png"), "--json", os.path.join(OUT, name + ".json"),
               "--seed", "3"]
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
    return json.load(open(os.path.join(OUT, name + ".json")))


def blob_mask(inside, x, y, path):
    """The blob id a cell should get: neighbours inside, diagonals only between two inside sides"""
    bits = [inside(x + dx, y + dy) for dx, dy in SIDES]
    mask = 0
    for i, bit in enumerate(bits):
        if i % 2 == 1 and (path or not (bits[i - 1] and bits[(i + 1) % 8])):
            continue
        mask |= bit << i
    return mask


def random_map(values):
    return [[random.choice(values) for _ in range(7)] for _ in range(6)]


def check_tiles(sheet, tiles, expected, what):
    """Every tile of a rule is one of the expected tile's variants, and every variant is there"""
    for tile in tiles:
        for key, value in expected.items():
            assert tile.get(key) == value, (what, tile, expected)
    assert sorted(t["variant"] for t in tiles) == list(range(sheet["variants"])), (what, tiles)


def check_unity(name, sheet, kind, layered=False):
    meta = open(os.path.join(OUT, name + ".png.meta")).read()
    by_index = {t["index"]: t for t in sheet["tiles"]}
    sprites = {}
    for line in meta.split("nameFileIdTable:\n")[1].splitlines():
        match = re.match(r"\s+\S+_(\d+): (-?\d+)$", line)
        if match:
            sprites[int(match.group(2))] = by_index[int(match.group(1))]
    assert len(sprites) == len(sheet["tiles"]), "a sprite per tile, each with its own id"
    for match in re.finditer(r"name: \S+_(\d+)\n\s+rect:\n\s+serializedVersion: 2\n\s+x: (\d+)\n\s+y: (\d+)", meta):
        index, x, y = map(int, match.groups())
        tile = by_index[index]
        assert (x, y) == (tile["x"], sheet["imageHeight"] - tile["y"] - sheet["tileHeight"]), (name, index)

    rule_tiles = {}
    for path in glob.glob(os.path.join(OUT, name + "_*.asset")):
        text = open(path).read()
        assert "guid: 9d1514134bc4fbd41bb739b1b9a49231" in text
        rules = []
        for block in text.split("  - m_Id: ")[1:]:
            tiles = [sprites[int(i)] for i in re.findall(r"\n    - \{fileID: (-?\d+)", block)]
            states = re.search(r"m_Neighbors: ([0-9a-f]*)", block).group(1)
            states = [int(states[i:i + 2], 16) for i in range(0, len(states), 8)]
            positions = [(int(x), int(y)) for x, y in re.findall(r"\{x: (-?\d+), y: (-?\d+), z: 0\}", block)]
            assert len(states) == len(positions)
            rules.append((list(zip(positions, states)), tiles))
        rule_tiles[os.path.basename(path)[len(name) + 1:-len(".asset")]] = rules

    # Asset names keep letters, digits, '_' and '-'
    names = [re.sub(r"[^A-Za-z0-9_-]", "_", n) for n in sheet["terrains"]]
    has_plain = any(t.get("plain") for t in sheet["tiles"])
    cells = 0
    for _ in range(100):
        grid = random_map(range(len(names)))
        h, w = len(grid), len(grid[0])
        terrain_at = lambda x, y: grid[y][x] if 0 <= x < w and 0 <= y < h else None
        for layer in range(len(names)) if layered else [None]:
            for y in range(h):
                for x in range(w):
                    t = grid[y][x]
                    if layer is not None:
                        # A tile map per terrain, painted where the terrain is that or higher
                        if t < layer:
                            continue
                        t = layer
                        same = lambda nx, ny: terrain_at(nx, ny) is not None and terrain_at(nx, ny) >= t
                    else:
                        same = lambda nx, ny: terrain_at(nx, ny) == t
                    if names[t] not in rule_tiles:
                        assert t == 0 and not has_plain, (name, t)
                        continue
                    # Unity: the first rule whose neighbours match; its y is up
                    tiles = next(tiles for conditions, tiles in rule_tiles[names[t]]
                                 if all(same(x + px, y - py) == (state == 1) for (px, py), state in conditions))
                    if kind == "corner":
                        corners = [terrain_at(x + dx, y + dy) for dx, dy in [(0, 0), (1, 0), (0, 1), (1, 1)]]
                        corners = [c if c is not None else 1 - t for c in corners]  # empty is "not this"
                        expected = {"corners": corners, "edges": [0, 0, 0, 0], "frame": 0}
                    elif t == 0:
                        expected = {"plain": True, "frame": 0}
                    else:
                        mask = blob_mask(lambda nx, ny: same(nx, ny), x, y, kind == "path")
                        expected = {"neighbours": mask, "terrain": t, "frame": 0}
                    check_tiles(sheet, tiles, expected, name)
                    cells += 1
    print(f"Unity {name}: {cells} cells match")


def check_ldtk(name, sheet, kind):
    project = json.load(open(os.path.join(OUT, name + ".ldtk")))
    tileset = project["defs"]["tilesets"][0]
    columns = -(-(tileset["pxWid"] - 2 * tileset["padding"]) // (tileset["tileGridSize"] + tileset["spacing"]))
    assert columns == tileset["__cWid"] == sheet["columns"] and tileset["pxWid"] == sheet["imageWidth"]
    layer = project["defs"]["layers"][0]
    rules = [rule for group in layer["autoRuleGroups"] for rule in group["rules"]]
    uids = [layer["uid"], tileset["uid"], project["levels"][0]["uid"]] + \
           [g["uid"] for g in layer["autoRuleGroups"]] + [r["uid"] for r in rules]
    assert len(uids) == len(set(uids)) and max(uids) < project["nextUid"], "unique uids below nextUid"
    at = {(t["column"], t["row"]): t for t in sheet["tiles"]}
    has_plain = any(t.get("plain") for t in sheet["tiles"])
    cells = 0
    for _ in range(100):
        grid = random_map(range(1, len(sheet["terrains"]) + 1))
        h, w = len(grid), len(grid[0])
        for y in range(h):
            for x in range(w):
                def matches(rule):
                    size = rule["size"]
                    for i, v in enumerate(rule["pattern"]):
                        nx, ny = x + i % size - size // 2, y + i // size - size // 2
                        c = grid[ny][nx] if 0 <= nx < w and 0 <= ny < h else rule["outOfBoundsValue"]
                        if v != 0 and (c is None or (v > 0 and c != v) or (v < 0 and c == -v)):
                            return False
                    return True
                rule = next((r for r in rules if matches(r)), None)
                if rule is None:
                    assert kind != "corner" and grid[y][x] == 1 and not has_plain, (name, x, y)
                    continue
                tiles = [at[(i[0] % columns, i[0] // columns)] for i in rule["tileRectsIds"]]
                if kind == "corner":
                    # Outside the level counts as the cell's own terrain
                    get = lambda nx, ny: grid[ny][nx] if 0 <= nx < w and 0 <= ny < h else grid[y][x]
                    corners = [get(x + dx, y + dy) - 1 for dx, dy in [(0, 0), (1, 0), (0, 1), (1, 1)]]
                    assert rule["tileXOffset"] == rule["tileYOffset"] == sheet["tileWidth"] // 2
                    expected = {"corners": corners, "edges": [0, 0, 0, 0], "frame": 0}
                elif grid[y][x] == 1:
                    expected = {"plain": True, "frame": 0}
                else:
                    inside = lambda nx, ny: not (0 <= nx < w and 0 <= ny < h) or grid[ny][nx] == 2
                    expected = {"neighbours": blob_mask(inside, x, y, kind == "path"), "frame": 0}
                check_tiles(sheet, tiles, expected, name)
                cells += 1
    print(f"LDtk {name}: {cells} cells match, {len(rules)} rules")


two = ["-t", TOP, "-b", BOTTOM]
for layout, kind, extra in [("dual", "corner", ["--variants", "2", "--padding", "2"]),
                            ("blob", "blob", ["--variants", "2"]), ("paths", "path", ["--variants", "2"]),
                            ("gamemaker", "blob", []), ("gamemaker16", "corner", ["--padding", "1"])]:
    name = "rules_" + layout
    sheet = run(name, *two, "--layout", layout, "--unity", "--ldtk", os.path.join(OUT, name + ".ldtk"), *extra)
    check_unity(name, sheet, kind)
    check_ldtk(name, sheet, kind)
three = ["--terrain", BOTTOM, "--terrain", TOP, "--terrain", BOTTOM]
sheet = run("rules_three", *three, "--ldtk", os.path.join(OUT, "rules_three.ldtk"))
check_ldtk("rules_three", sheet, "corner")
sheet = run("rules_layered", *three, "--layout", "blob", "--unity")
check_unity("rules_layered", sheet, "blob", layered=True)
print("All engine rule checks passed")

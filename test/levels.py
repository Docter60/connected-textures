"""Checks the level files ct writes (Tiled maps, Godot scenes, LDtk levels, GML) and the GameMaker
package and Godot project: the tiles each places must draw the same picture as the level's .png,
which renderMap draws, and the files must be complete.

Usage: python3 -I levels.py <ct program> <test image> <other test image> <output folder>
"""
import json
import os
import random
import re
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile
import zlib

CT, A, B, OUT = sys.argv[1:5]
os.makedirs(OUT, exist_ok=True)
random.seed(2)


def read_png(path):
    """(width, height, channels, rows of samples) of an 8-bit non-interlaced PNG without a palette"""
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat = 8, b""
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color = struct.unpack(">IIBB", body[:10])
            assert depth == 8 and color in (0, 2, 4, 6), (path, depth, color)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    channels = {0: 1, 2: 3, 4: 2, 6: 4}[color]
    raw, stride, rows, previous = zlib.decompress(idat), width * channels, [], bytearray(width * channels)
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b, c = previous[i], previous[i - channels] if i >= channels else 0
            if kind == 1: line[i] = (line[i] + a) & 255
            elif kind == 2: line[i] = (line[i] + b) & 255
            elif kind == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        previous = line
    return width, height, channels, rows


class Canvas:
    """Draws sheet tiles the way renderMap does (blit, or blitOver for tiles with alpha)"""
    def __init__(self, width, height, channels):
        self.width, self.height, self.channels = width, height, channels
        self.rows = [bytearray(width * channels) for _ in range(height)]

    def draw(self, sheet, sx, sy, w, h, x, y, over):
        _, _, ch, src = sheet
        for j in range(h):
            for i in range(w):
                s = src[sy + j][(sx + i) * ch:(sx + i + 1) * ch]
                d = self.rows[y + j]
                at = (x + i) * ch
                if not over or ch not in (2, 4):
                    d[at:at + ch] = s
                    continue
                a = s[ch - 1] / 255
                if a <= 0:
                    continue
                for c in range(ch):
                    v = a + d[at + c] / 255 * (1 - a) if c == ch - 1 else (s[c] * a + d[at + c] * (1 - a)) / 255
                    d[at + c] = int(min(max(v, 0.0), 1.0) * 255 + 0.5)

    def matches(self, png, tolerance=0, skip=()):
        """Whether the picture is the same, apart from the rectangles (x, y, w, h) in skip"""
        width, height, channels, rows = png
        assert (width, height, channels) == (self.width, self.height, self.channels)
        for x, y, w, h in skip:  # take those from the picture
            for j in range(h):
                self.rows[y + j][x * channels:(x + w) * channels] = rows[y + j][x * channels:(x + w) * channels]
        worst = max((abs(a - b) for r1, r2 in zip(self.rows, rows) for a, b in zip(r1, r2)), default=0)
        return worst <= tolerance, worst


def random_level(columns, rows, terrains):
    level = [[0] * columns for _ in range(rows)]
    for _ in range(6):
        t, cx, cy, r = random.randrange(1, terrains), random.randrange(columns), random.randrange(rows), random.uniform(1, 3)
        for y in range(rows):
            for x in range(columns):
                if (x - cx) ** 2 + (y - cy) ** 2 <= r * r:
                    level[y][x] = t
    return ["".join(str(t) for t in row) for row in level]


def check(name, terrains, layout, extra=(), ldtk=True, gamemaker=True):
    textures = [A, B, A, B][:terrains]
    level = random_level(11, 8, terrains)
    level_path = os.path.join(OUT, name + "_map.txt")
    open(level_path, "w").write("# a test level\n" + "\n".join(level) + "\n")
    base = os.path.join(OUT, name)
    command = [CT, *sum((["--terrain", t] for t in textures), []), "-o", base + ".png", "--seed", "5",
               "--layout", layout, *extra, "--json", base + ".json", "--tiled", base + ".tsx", "--godot", base + ".tres",
               "--level", level_path, "--level-out", base + ".tmx", "--level-out", base + ".tscn",
               "--level-out", base + "_level.png", "--level-out", base + "_level.gml",
               "--level-out", base + "_level_gm1.gml", "--godot-project", base + "_godot"]
    if ldtk:
        command += ["--ldtk", base + ".ldtk"]
    if gamemaker:
        command += ["--gml", base + ".gml", "--gamemaker-package", base + ".yymps"]
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
    sheet_info = json.load(open(base + ".json"))
    sheet = read_png(base + ".png")
    picture = read_png(base + "_level.png")
    w, h, pad = sheet_info["tileWidth"], sheet_info["tileHeight"], sheet_info["padding"]
    iso = sheet_info["projection"] == "isometric"
    columns = sheet_info["columns"]
    corner = sheet_info["kind"] == "corner"
    map_columns, map_rows = (len(level[0]) - 1, len(level) - 1) if corner else (len(level[0]), len(level))
    tolerance = 1 if iso and sheet_info["layered"] else 0

    def cell_xy(index):
        return pad + index % columns * (w + 2 * pad), pad + index // columns * (h + 2 * pad)

    def position(c, r):
        return ((c - r + map_rows - 1) * w // 2, (c + r) * h // 2) if iso else (c * w, r * h)

    # Tiled: a layer of global ids per map layer, drawn in renderMap's order
    tmx = ET.parse(base + ".tmx").getroot()
    assert tmx.get("orientation") == ("isometric" if iso else "orthogonal")
    assert tmx.find("tileset").get("source") == name + ".tsx"
    layers = [[int(v) for v in l.find("data").text.replace("\n", "").split(",")] for l in tmx.findall("layer")]
    canvas = Canvas(picture[0], picture[1], picture[2])
    order = []  # (layer, cell) in the order renderMap draws them
    if len(layers) == 1:
        order = [(0, i) for i in range(map_columns * map_rows)]
    else:
        for l in range(1, len(layers)):
            for i in range(map_columns * map_rows):
                if l == 1:
                    order.append((0, i))
                order.append((l, i))
    empty = []  # cells left empty, where renderMap draws the plain tile the layout lacks
    for l, i in order:
        gid = layers[l][i]
        x, y = position(i % map_columns, i // map_columns)
        if gid:
            canvas.draw(sheet, *cell_xy(gid - 1), w, h, x, y, l > 0 or iso)
        elif len(layers) == 1:
            empty.append((x, y, w, h))
    assert not empty or layout == "gamemaker", (name, "cells left empty")
    ok, worst = canvas.matches(picture, tolerance, empty)
    assert ok, (name, "Tiled map draws a different picture", worst)

    # Godot: TileMapLayer cells (stacked rows for isometric tile sets) draw the same tiles
    scene = open(base + ".tscn").read()
    assert 'path="' + name + '.tres"' in scene
    nodes = []
    for data in re.findall(r"tile_map_data = PackedByteArray\(([^)]*)\)", scene):
        raw = bytes(int(v) for v in data.split(","))
        assert raw[:2] == b"\0\0" and (len(raw) - 2) % 12 == 0
        cells = {}
        for k in range(2, len(raw), 12):
            x, y, source, ax, ay, alt = struct.unpack("<hhHHHH", raw[k:k + 12])
            assert source == 0 and alt == 0
            if iso:  # back to the map's column and row
                c_minus_r = 2 * x + (y & 1)
                c, r = (y + c_minus_r) // 2, (y - c_minus_r) // 2
            else:
                c, r = x, y
            cells[r * map_columns + c] = ay * columns + ax + 1
        nodes.append(cells)
    assert len(nodes) == len(layers)
    for l, layer in enumerate(layers):
        assert {i: g for i, g in enumerate(layer) if g} == nodes[l], (name, "Godot and Tiled place different tiles")

    # GML: the level's digits, row by row
    for gml in (base + "_level.gml", base + "_level_gm1.gml"):
        text = open(gml).read()
        assert '"' + "".join(level) + '"' in text and ("function " in text) == (not gml.endswith("gm1.gml")), gml

    # LDtk: the IntGrid holds the level, and every auto tile is the one LDtk's first matching rule puts there
    if ldtk:
        project = json.load(open(base + ".ldtk"))
        layer_def = project["defs"]["layers"][0]
        rules = [rule for group in layer_def["autoRuleGroups"] for rule in group["rules"]]
        instance = project["levels"][0]["layerInstances"][0]
        cw, chh = instance["__cWid"], instance["__cHei"]
        values = instance["intGridCsv"]
        assert values == [int(c) + 1 for row in level for c in row]
        assert project["levels"][0]["pxWid"] == cw * w
        placed = {}
        for tile in instance["autoLayerTiles"]:
            placed[tile["d"][1]] = tile
        for cy in range(chh):
            for cx in range(cw):
                def matches(rule):
                    size = rule["size"]
                    for i, v in enumerate(rule["pattern"]):
                        nx, ny = cx + i % size - size // 2, cy + i // size - size // 2
                        c = values[ny * cw + nx] if 0 <= nx < cw and 0 <= ny < chh else rule["outOfBoundsValue"]
                        if v != 0 and ((v > 0 and c != v) or (v < 0 and c == -v)):
                            return False
                    return True
                rule = next((r for r in rules if matches(r)), None)
                tile = placed.get(cy * cw + cx)
                if rule is None:
                    assert tile is None, (name, cx, cy)
                    continue
                assert tile and tile["d"][0] == rule["uid"] and [tile["t"]] in rule["tileRectsIds"], (name, cx, cy)
                assert tile["src"] == list(cell_xy(tile["t"])), (name, "LDtk source rectangle")
                offset = rule["tileXOffset"]
                assert tile["px"] == [cx * w + offset, cy * h + offset]

    # GameMaker package: a zip of JSON resources, PNGs of the right size, and the scripts
    if gamemaker:
        package = zipfile.ZipFile(base + ".yymps")
        assert package.testzip() is None
        files = package.namelist()
        for f in files:
            if f.endswith((".yy", ".json")):
                json.loads(package.read(f))
        tileset = json.loads(package.read(next(f for f in files if f.startswith("tilesets/"))))
        assert tileset["tile_count"] == sheet_info["columns"] * sheet_info["rows"]
        assert tileset["tileWidth"] == w and tileset["tilexoff"] == pad and tileset["tilehsep"] == 2 * pad
        if layout in ("gamemaker", "gamemaker16"):
            sizes = [len(a["tiles"]) for a in tileset["autoTileSets"]]
            assert sizes == [47 if layout == "gamemaker" else 16] * (terrains - 1 if sheet_info["layered"] else 1), sizes
        sprite = json.loads(package.read(f"sprites/spr_{name}/spr_{name}.yy"))
        assert (sprite["width"], sprite["height"]) == (sheet[0], sheet[1])
        frame = sprite["frames"][0]["name"]
        png = package.read(f"sprites/spr_{name}/{frame}.png")
        assert struct.unpack(">II", png[16:24]) == (sheet[0], sheet[1])
        scripts = "".join(package.read(f).decode() for f in files if f.endswith(".gml"))
        for needed in (f"function {name}_place(", f"function {name}_level(", f"{name}_place(layer_tilemap_create("):
            assert needed in scripts, (name, needed)

    # Godot project: every resource the scene names is there
    project = os.path.join(base + "_godot")
    main = open(os.path.join(project, "main.tscn")).read()
    for path in re.findall(r'path="res://([^"]+)"', main):
        assert os.path.exists(os.path.join(project, path)), path
    assert 'run/main_scene="res://main.tscn"' in open(os.path.join(project, "project.godot")).read()
    tres = open(os.path.join(project, name + ".tres")).read()
    assert f'path="res://{name}.png"' in tres
    print(f"{name}: {map_columns}x{map_rows} tiles match in every format")


check("dual", 2, "dual", ["--variants", "2", "--padding", "1"])
check("three", 3, "dual", ["--variants", "2"])
check("crossings", 2, "dual", ["--crossings", "2"], ldtk=False)
check("blob", 2, "blob", ["--variants", "2"])
check("layered", 3, "blob", [], ldtk=False)
check("paths", 2, "paths", [])
check("gm47", 2, "gamemaker", ["--frames", "2"])
check("gm16", 2, "gamemaker16", [])
check("gmlayered", 3, "gamemaker", [], ldtk=False)
check("isodual", 2, "dual", ["--isometric"], ldtk=False, gamemaker=False)
check("isolayered", 3, "blob", ["--isometric"], ldtk=False, gamemaker=False)
print("All level checks passed")

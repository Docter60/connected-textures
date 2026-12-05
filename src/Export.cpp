/**
 * @file Export.cpp
 *
 * Export implementation file
 */
#include "Export.h"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <stdexcept>

namespace ct {

namespace {

std::string xmlEscape(const std::string& text) {
    std::string out;
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}


std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\')
            out += '\\';
        out += c;
    }
    return out + "\"";
}


/** Average colour of a tile as RGB in [0, 1], for terrain colours in editors */
std::array<double, 3> averageColor(const Image& image) {
    std::array<double, 3> sum{};
    const int color = image.channels == 2 || image.channels == 4 ? image.channels - 1 : image.channels;
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
            for (int c = 0; c < 3; ++c)
                sum[c] += image.sample(x, y, color >= 3 ? c : 0);
    const double count = (double)image.width * image.height * image.maxValue();
    for (double& v : sum)
        v /= count;
    return sum;
}


std::string hexColor(const std::array<double, 3>& rgb) {
    char text[8];
    std::snprintf(text, sizeof text, "#%02x%02x%02x", (int)(rgb[0] * 255 + 0.5), (int)(rgb[1] * 255 + 0.5),
                  (int)(rgb[2] * 255 + 0.5));
    return text;
}


/** The tile that is all terrain t, or NO_TILE */
int plainTile(const TileSet& set, int t) {
    if (set.kind == TileKind::Corner) {
        CornerTile tile;
        for (int& c : tile.corners)
            c = t;
        return set.cornerId(tile);
    }
    if (t == 0)
        return BLOB_EMPTY;
    return set.layered ? (t - 1) * BLOB_LAYER_STRIDE + 255 : 255;
}


struct SheetGrid {
    int columns, rows;
    int blockColumns; ///< tiles between a tile and its next frame
};

SheetGrid sheetGrid(const TileSet& set, Layout layout) {
    SheetGrid grid;
    sheetSize(set, layout, grid.columns, grid.rows);
    grid.blockColumns = layoutBlock(set, layout).columns * set.variants;
    return grid;
}


/** Index of a sheet cell's tile, counting row by row */
int tileIndex(const SheetCell& cell, const SheetGrid& grid) {
    return cell.row * grid.columns + cell.column;
}


/** Sheet index of the first cell holding a tile id, or -1 */
int findTile(const std::vector<SheetCell>& cells, const SheetGrid& grid, int id) {
    for (const SheetCell& cell : cells)
        if (cell.id == id)
            return tileIndex(cell, grid);
    return -1;
}


/** Whether a tile takes part in terrain painting: a first-frame tile with the first crossings */
bool paintable(const TileSet& set, const SheetCell& cell) {
    if (cell.id == NO_TILE || cell.frame != 0)
        return false;
    if (set.kind != TileKind::Corner)
        return true;
    CornerTile tile = set.cornerTile(cell.id);
    return tile.edges[0] == 0 && tile.edges[1] == 0 && tile.edges[2] == 0 && tile.edges[3] == 0;
}


/** The terrain whose texture covers most of a corner tile: the most corners, ties to the higher */
int centreTerrain(const CornerTile& tile, int terrains) {
    int best = 0, bestCount = 0;
    for (int t = 0; t < terrains; ++t) {
        int count = 0;
        for (int c : tile.corners)
            count += c == t ? 1 : 0;
        if (count >= bestCount && count > 0) {
            best = t;
            bestCount = count;
        }
    }
    return best;
}


std::string jsonString(const std::string& text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += (char)c;
        } else if (c < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
            out += escaped;
        } else {
            out += (char)c;
        }
    }
    return out + "\"";
}

} // namespace


std::string ExportInfo::terrainName(int t) const {
    if (t >= 0 && t < (int)terrainNames.size() && !terrainNames[t].empty())
        return terrainNames[t];
    return "terrain " + std::to_string(t);
}


std::string relativeImagePath(const fs::path& file, const fs::path& image) {
    fs::path folder = fs::absolute(file).parent_path();
    fs::path relative = fs::absolute(image).lexically_normal().lexically_relative(folder.lexically_normal());
    return (relative.empty() ? image : relative).generic_string();
}


std::string tiledTileset(const TileSet& set, Layout layout, const ExportInfo& info) {
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const bool corner = set.kind == TileKind::Corner;
    const int n = set.terrains;
    // Colour c (from 1) is terrain n - c: the highest terrain first
    const int highest = n - 1, lowestColored = corner ? 0 : 1;

    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<tileset version=\"1.10\" tiledversion=\"1.10.2\" name=\"" << xmlEscape(info.name) << "\" tilewidth=\""
        << set.tileWidth << "\" tileheight=\"" << set.tileHeight << "\" tilecount=\"" << grid.columns * grid.rows
        << "\" columns=\"" << grid.columns << "\""
        << (info.padding > 0 ? " spacing=\"" + std::to_string(2 * info.padding) + "\" margin=\"" +
                                   std::to_string(info.padding) + "\""
                             : std::string())
        << ">\n"
        << " <image source=\"" << xmlEscape(info.image) << "\" width=\"" << info.imageWidth << "\" height=\""
        << info.imageHeight << "\"/>\n";

    // Animations: every first-frame tile cycles through its frames, a block apart
    if (set.frames > 1) {
        const int duration = (int)std::lround(1000.0 / info.frameRate);
        for (const SheetCell& cell : cells) {
            if (cell.id == NO_TILE || cell.frame != 0)
                continue;
            const int index = tileIndex(cell, grid);
            out << " <tile id=\"" << index << "\">\n  <animation>\n";
            for (int f = 0; f < set.frames; ++f)
                out << "   <frame tileid=\"" << index + f * grid.blockColumns << "\" duration=\"" << duration << "\"/>\n";
            out << "  </animation>\n </tile>\n";
        }
    }

    out << " <wangsets>\n"
        << "  <wangset name=\"" << xmlEscape(info.name) << "\" type=\"" << (corner ? "corner" : "mixed")
        << "\" tile=\"" << findTile(cells, grid, plainTile(set, highest)) << "\">\n";
    for (int t = highest; t >= lowestColored; --t) {
        const int plain = plainTile(set, t);
        out << "   <wangcolor name=\"" << xmlEscape(info.terrainName(t)) << "\" color=\""
            << hexColor(averageColor(set.image(plain))) << "\" tile=\"" << findTile(cells, grid, plain)
            << "\" probability=\"1\"/>\n";
    }

    for (const SheetCell& cell : cells) {
        if (!paintable(set, cell))
            continue;
        // wangid order: top, top-right, right, bottom-right, bottom, bottom-left, left, top-left
        std::array<int, 8> wang{};
        if (corner) {
            const CornerTile tile = set.cornerTile(cell.id);
            auto color = [&](int c) { return n - tile.corners[c]; };
            wang = {0, color(1), 0, color(3), 0, color(2), 0, color(0)};
        } else {
            const int mask = cell.id == BLOB_EMPTY ? 0 : cell.id % BLOB_LAYER_STRIDE;
            if (mask == 0)
                continue; // Tiled ignores a Wang id with nothing set
            const int color = n - set.blobTerrain(cell.id);
            // The blob neighbour bits are in the same clockwise order as Tiled's Wang ids
            for (int i = 0; i < 8; ++i)
                wang[i] = ((mask >> i) & 1) * color;
        }
        out << "   <wangtile tileid=\"" << tileIndex(cell, grid) << "\" wangid=\"";
        for (int i = 0; i < 8; ++i)
            out << (i ? "," : "") << wang[i];
        out << "\"/>\n";
    }
    out << "  </wangset>\n"
        << " </wangsets>\n"
        << "</tileset>\n";
    return out.str();
}


std::string godotTileset(const TileSet& set, Layout layout, const ExportInfo& info) {
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const bool corner = set.kind == TileKind::Corner;
    const int n = set.terrains;
    // Godot terrain g is terrain n - 1 - g: the highest terrain first
    auto godotTerrain = [&](int t) { return n - 1 - t; };

    std::ostringstream out;
    out << "[gd_resource type=\"TileSet\" load_steps=3 format=3]\n\n"
        << "[ext_resource type=\"Texture2D\" path=" << quoted(info.image) << " id=\"1_sheet\"]\n\n"
        << "[sub_resource type=\"TileSetAtlasSource\" id=\"TileSetAtlasSource_sheet\"]\n"
        << "texture = ExtResource(\"1_sheet\")\n"
        << "texture_region_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n";
    if (info.padding > 0) {
        out << "margins = Vector2i(" << info.padding << ", " << info.padding << ")\n"
            << "separation = Vector2i(" << 2 * info.padding << ", " << 2 * info.padding << ")\n";
    }

    for (const SheetCell& cell : cells) {
        // Later frames are part of their first frame's animation, not tiles of their own
        if (cell.id == NO_TILE || cell.frame != 0)
            continue;
        const std::string key = std::to_string(cell.column) + ":" + std::to_string(cell.row) + "/";
        out << key << "0 = 0\n";
        if (set.frames > 1) {
            out << key << "animation_columns = 0\n"
                << key << "animation_separation = Vector2i(" << grid.blockColumns - 1 << ", 0)\n"
                << key << "animation_speed = " << info.frameRate << "\n"
                << key << "animation_frames_count = " << set.frames << "\n";
            for (int f = 0; f < set.frames; ++f)
                out << key << "animation_frame_" << f << "/duration = 1.0\n";
        }
        if (!paintable(set, cell))
            continue;
        const std::string tile = key + "0/";
        if (corner) {
            // Godot only compares the centre of the cells being painted, which always use the
            // plain tiles, so the centre of a transition tile is its main texture
            const CornerTile c = set.cornerTile(cell.id);
            const char* names[4] = {"top_left_corner", "top_right_corner", "bottom_left_corner", "bottom_right_corner"};
            out << tile << "terrain_set = 0\n" << tile << "terrain = " << godotTerrain(centreTerrain(c, n)) << "\n";
            for (int i = 0; i < 4; ++i)
                out << tile << "terrains_peering_bit/" << names[i] << " = " << godotTerrain(c.corners[i]) << "\n";
        } else if (cell.id != BLOB_EMPTY) {
            // Each texture drawn over the one below is a terrain; neighbours without it are left empty
            const int terrain = godotTerrain(set.blobTerrain(cell.id));
            const int mask = cell.id % BLOB_LAYER_STRIDE;
            const char* names[8] = {"top_side", "top_right_corner", "right_side", "bottom_right_corner",
                                    "bottom_side", "bottom_left_corner", "left_side", "top_left_corner"};
            out << tile << "terrain_set = 0\n" << tile << "terrain = " << terrain << "\n";
            for (int i = 0; i < 8; ++i)
                if ((mask >> i) & 1)
                    out << tile << "terrains_peering_bit/" << names[i] << " = " << terrain << "\n";
        }
    }
    // Godot keys tiles by "column:row/alternative"; the first form above is "column:row/0 = 0"

    auto godotColor = [](const std::array<double, 3>& rgb) {
        std::ostringstream c;
        c.precision(4);
        c << "Color(" << rgb[0] << ", " << rgb[1] << ", " << rgb[2] << ", 1)";
        return c.str();
    };
    out << "\n[resource]\n"
        << "tile_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n"
        << "terrain_set_0/mode = " << (corner ? 1 : 0) << "\n";
    for (int t = n - 1; t >= (corner ? 0 : 1); --t) {
        const int g = godotTerrain(t);
        out << "terrain_set_0/terrain_" << g << "/name = " << quoted(info.terrainName(t)) << "\n"
            << "terrain_set_0/terrain_" << g << "/color = " << godotColor(averageColor(set.image(plainTile(set, t))))
            << "\n";
    }
    out << "sources/0 = SubResource(\"TileSetAtlasSource_sheet\")\n";
    return out.str();
}


std::string gameMakerAutoTile(const TileSet& set, Layout layout, const ExportInfo& info) {
    if (layout != Layout::GameMaker && layout != Layout::GameMaker16)
        throw std::invalid_argument("GameMaker auto tiles need the gamemaker or gamemaker16 layout");
    const std::vector<SheetCell> cells = sheetCells(set, layout); // in template order
    const SheetGrid grid = sheetGrid(set, layout);
    const int autoTiles = set.layered ? set.terrains - 1 : 1;

    // The tiles of each auto tile, in template order (first frame only)
    std::vector<std::string> tiles(autoTiles);
    for (const SheetCell& cell : cells) {
        if (cell.frame != 0 || cell.id == NO_TILE || cell.id == BLOB_EMPTY)
            continue;
        const int a = set.layered ? cell.id / BLOB_LAYER_STRIDE : 0;
        tiles[a] += std::to_string(tileIndex(cell, grid)) + ",";
    }
    const char* templateName = layout == Layout::GameMaker ? "47-tile" : "16-tile";
    auto autoTileName = [&](int a) {
        std::string name = set.layered ? info.terrainName(a + 1) : "autotile_1";
        for (char& c : name)
            if (!std::isalnum((unsigned char)c))
                c = '_';
        return name;
    };
    std::string modern, studio;
    for (int a = 0; a < autoTiles; ++a) {
        const std::string name = autoTileName(a);
        modern += "{\"$GMAutoTileSet\":\"\",\"%Name\":\"" + name + "\",\"closed_edge\":false,\"name\":\"" + name +
                  "\",\"resourceType\":\"GMAutoTileSet\",\"resourceVersion\":\"2.0\",\"tiles\":[" + tiles[a] + "],},";
        studio += "{\"tiles\":[" + tiles[a] + "],\"closed_edge\":false,\"resourceVersion\":\"1.0\",\"name\":\"" + name +
                  "\",\"tags\":[],\"resourceType\":\"GMAutoTileSet\",},";
    }

    std::ostringstream out;
    out << "GameMaker auto tile set for " << info.image << " (" << templateName << " template)\n"
        << "\n"
        << "1. Import " << info.image << " as a sprite.\n"
        << "2. Create a tile set from the sprite with tile width " << set.tileWidth << " and tile height "
        << set.tileHeight << ", "
        << (info.padding > 0 ? "a tile offset of " + std::to_string(info.padding) + " (x and y) and a tile separation of " +
                                   std::to_string(2 * info.padding) + " (x and y).\n"
                             : std::string("and no offset or separation.\n"));
    if (!set.layered) {
        out << "3. Add an auto tile set to it using the " << templateName << " template. The tiles are already\n"
            << "   in template order: slot n is tile n + 1 (tile 0 is GameMaker's empty tile).\n"
            << "   To skip assigning them by hand, close GameMaker, open the tile set's .yy file\n"
            << "   (tilesets/<name>/<name>.yy) in a text editor, and replace the \"tiles\" list of the\n"
            << "   auto tile set with:\n"
            << "\n"
            << "   \"tiles\":[" << tiles[0] << "],\n"
            << "\n"
            << "   Or, if the file has no auto tile set yet, replace \"autoTileSets\":[], with the line\n"
            << "   for your GameMaker version:\n";
    } else {
        out << "3. Add an auto tile set for each terrain using the 47-tile template:\n";
        for (int a = 0; a < autoTiles; ++a)
            out << "   " << autoTileName(a) << ": tiles " << tiles[a].substr(0, tiles[a].size() - 1) << "\n";
        out << "   (in template order: slot n of terrain k's auto tile is the n-th tile listed).\n"
            << "   To skip assigning them by hand, close GameMaker, open the tile set's .yy file\n"
            << "   (tilesets/<name>/<name>.yy) in a text editor, and replace \"autoTileSets\":[...],\n"
            << "   with the line for your GameMaker version:\n";
    }
    out << "\n"
        << "   GameMaker 2024 and later:\n"
        << "   \"autoTileSets\":[" << modern << "],\n"
        << "\n"
        << "   GameMaker Studio 2.3:\n"
        << "   \"autoTileSets\":[" << studio << "],\n"
        << "\n";
    if (set.layered) {
        out << "4. Make a tile layer for each terrain, the lowest at the bottom: fill the lowest layer\n"
            << "   with the plain " << info.terrainName(0) << " tile (tile " << findTile(cells, grid, BLOB_EMPTY)
            << "), and paint each higher terrain with its auto tile on its\n"
            << "   own layer above. Each auto tile is transparent around its terrain, so the layers\n"
            << "   below show through.\n";
    } else {
        out << "4. Paint with the auto tile in a tile layer. "
            << (layout == Layout::GameMaker
                    ? "Painted cells are the top texture; leave a tile layer of\n   the plain bottom texture underneath for the rest.\n"
                    : "The brush paints the top texture over the bottom texture.\n");
    }
    if (set.frames > 1) {
        out << "\n"
            << "Animation: the sheet holds " << set.frames << " frames side by side; frame k of tile i is tile\n"
            << "i + " << grid.blockColumns << " * k. In the tile set editor's Tile Animation section, add an\n"
            << "animation of " << set.frames << " frames for each tile, made of tiles i, i + " << grid.blockColumns
            << ", i + " << 2 * grid.blockColumns << ", ..., and set the\n"
            << "animation speed to " << info.frameRate << " frames per second.\n";
    }
    return out.str();
}


std::string sheetJson(const TileSet& set, Layout layout, const ExportInfo& info) {
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const bool corner = set.kind == TileKind::Corner;

    std::ostringstream out;
    out << "{\n"
        << "  \"image\": " << jsonString(info.image) << ",\n"
        << "  \"imageWidth\": " << info.imageWidth << ",\n"
        << "  \"imageHeight\": " << info.imageHeight << ",\n"
        << "  \"tileWidth\": " << set.tileWidth << ",\n"
        << "  \"tileHeight\": " << set.tileHeight << ",\n"
        << "  \"columns\": " << grid.columns << ",\n"
        << "  \"rows\": " << grid.rows << ",\n"
        << "  \"padding\": " << info.padding << ",\n"
        << "  \"layout\": " << jsonString(layoutInfo(layout).name) << ",\n"
        << "  \"kind\": " << jsonString(corner ? "corner" : "blob") << ",\n"
        << "  \"layered\": " << (set.layered ? "true" : "false") << ",\n"
        << "  \"terrains\": [";
    for (int t = 0; t < set.terrains; ++t)
        out << (t ? ", " : "") << jsonString(info.terrainName(t));
    out << "],\n"
        << "  \"crossings\": " << set.crossings << ",\n"
        << "  \"variants\": " << set.variants << ",\n"
        << "  \"frames\": " << set.frames << ",\n"
        << "  \"frameRate\": " << info.frameRate << ",\n"
        << "  \"tiles\": [\n";
    bool first = true;
    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        out << (first ? "" : ",\n") << "    {\"index\": " << tileIndex(cell, grid) << ", \"column\": " << cell.column
            << ", \"row\": " << cell.row << ", \"x\": " << info.padding + cell.column * (set.tileWidth + 2 * info.padding)
            << ", \"y\": " << info.padding + cell.row * (set.tileHeight + 2 * info.padding) << ", \"id\": " << cell.id << ", \"variant\": " << cell.variant
            << ", \"frame\": " << cell.frame;
        if (corner) {
            const CornerTile tile = set.cornerTile(cell.id);
            out << ", \"corners\": [" << tile.corners[0] << ", " << tile.corners[1] << ", " << tile.corners[2] << ", "
                << tile.corners[3] << "], \"edges\": [" << tile.edges[0] << ", " << tile.edges[1] << ", "
                << tile.edges[2] << ", " << tile.edges[3] << "]";
        } else if (cell.id == BLOB_EMPTY) {
            out << ", \"terrain\": 0, \"plain\": true";
        } else {
            out << ", \"terrain\": " << set.blobTerrain(cell.id) << ", \"neighbours\": " << cell.id % BLOB_LAYER_STRIDE;
        }
        out << "}";
        first = false;
    }
    out << "\n  ]\n}\n";
    return out.str();
}


std::string gml1Script(const TileSet& set, Layout layout, const std::string& scriptName, int padding) {
    if (layout != Layout::Blob && layout != Layout::GameMaker)
        throw std::invalid_argument("The GameMaker 1 script needs the blob or gamemaker layout");
    if (set.variants > 1 || set.frames > 1 || set.layered)
        throw std::invalid_argument("The GameMaker 1 script uses one variant and frame of two terrains");
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);

    // For every neighbour mask, the sheet cell of its tile, as one character from '(' (40) on;
    // that range has no quotes or backslashes
    std::string lookup;
    for (int n = 0; n < 256; ++n)
        lookup += (char)(40 + findTile(cells, grid, reduceBlobMask(n)));
    const int emptyCell = findTile(cells, grid, BLOB_EMPTY);

    std::ostringstream out;
    out << "/// " << scriptName << "(background, grid, x, y, depth)\n"
        << "// Generated by connected-textures for a " << set.tileWidth << "x" << set.tileHeight
        << " tile sheet in the " << layoutInfo(layout).name << " layout.\n"
        << "// Adds a tile for every cell of a ds_grid: cells that are not 0 get the tile of top texture\n"
        << "// that matches their neighbours"
        << (emptyCell >= 0 ? ", and cells that are 0 get the plain bottom texture.\n" : "; cells that are 0 are left empty.\n")
        << "// background: the background resource holding the sheet; x, y: room position of cell (0, 0)\n"
        << "var bg, grid, ox, oy, d, tw, th, gw, gh, i, j, n, cell, lookup;\n"
        << "bg = argument0;\n"
        << "grid = argument1;\n"
        << "ox = argument2;\n"
        << "oy = argument3;\n"
        << "d = argument4;\n"
        << "tw = " << set.tileWidth << ";\n"
        << "th = " << set.tileHeight << ";\n"
        << "lookup = \"" << lookup << "\";\n"
        << "gw = ds_grid_width(grid);\n"
        << "gh = ds_grid_height(grid);\n"
        << "for (j = 0; j < gh; j += 1) {\n"
        << "    for (i = 0; i < gw; i += 1) {\n"
        << "        cell = -1;\n"
        << "        if (ds_grid_get(grid, i, j) != 0) {\n"
        << "            // Neighbours that are top texture: N 1, NE 2, E 4, SE 8, S 16, SW 32, W 64, NW 128\n"
        << "            n = 0;\n";
    const struct {
        int dx, dy, bit;
    } neighbours[8] = {{0, -1, 1}, {1, -1, 2}, {1, 0, 4}, {1, 1, 8}, {0, 1, 16}, {-1, 1, 32}, {-1, 0, 64}, {-1, -1, 128}};
    for (const auto& nb : neighbours) {
        std::string x = nb.dx == 0 ? "i" : (nb.dx > 0 ? "i + 1" : "i - 1");
        std::string y = nb.dy == 0 ? "j" : (nb.dy > 0 ? "j + 1" : "j - 1");
        std::string inside;
        if (nb.dx < 0) inside += "i > 0";
        if (nb.dx > 0) inside += "i < gw - 1";
        if (nb.dy != 0) inside += std::string(inside.empty() ? "" : " && ") + (nb.dy < 0 ? "j > 0" : "j < gh - 1");
        out << "            if (" << inside << ") { if (ds_grid_get(grid, " << x << ", " << y << ") != 0) n += "
            << nb.bit << "; }\n";
    }
    out << "            cell = ord(string_char_at(lookup, n + 1)) - 40;\n"
        << "        }";
    if (emptyCell >= 0)
        out << " else {\n            cell = " << emptyCell << ";\n        }";
    out << "\n"
        << "        if (cell >= 0) {\n"
        << "            tile_add(bg, " << padding << " + (cell mod " << grid.columns << ") * " << set.tileWidth + 2 * padding
        << ", " << padding << " + (cell div " << grid.columns << ") * " << set.tileHeight + 2 * padding
        << ", tw, th, ox + i * tw, oy + j * th, d);\n"
        << "        }\n"
        << "    }\n"
        << "}\n";
    return out.str();
}

} // namespace ct

/**
 * @file Export.cpp
 *
 * Export implementation file
 */
#include "Export.h"
#include "ExportDetail.h"
#include "Level.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace ct {

namespace detail {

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
    // Path sets have no plain tile above the lowest terrain: the crossroads stands for it
    const int full = set.kind == TileKind::Path ? (BLOB_N | BLOB_E | BLOB_S | BLOB_W) : 255;
    return set.layered ? (t - 1) * BLOB_LAYER_STRIDE + full : full;
}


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

} // namespace detail

using namespace detail;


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
        << (set.isometric ? " <grid orientation=\"isometric\" width=\"" + std::to_string(set.tileWidth) + "\" height=\"" +
                                std::to_string(set.tileHeight) + "\"/>\n"
                          : std::string())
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
        << "  <wangset name=\"" << xmlEscape(info.name) << "\" type=\"" << (corner ? "corner" : set.kind == TileKind::Path ? "edge" : "mixed")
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
            // The blob neighbour bits are in the same clockwise order as Tiled's Wang ids (path
            // tiles have side bits only)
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
    const bool normals = !info.normalImage.empty();
    out << "[gd_resource type=\"TileSet\" load_steps=" << (normals ? 5 : 3) << " format=3]\n\n"
        << "[ext_resource type=\"Texture2D\" path=" << quoted(info.image) << " id=\"1_sheet\"]\n\n";
    if (normals) {
        // The sheet and its normal map together, so 2D lights light the tiles
        out << "[ext_resource type=\"Texture2D\" path=" << quoted(info.normalImage) << " id=\"2_normal\"]\n\n"
            << "[sub_resource type=\"CanvasTexture\" id=\"CanvasTexture_sheet\"]\n"
            << "diffuse_texture = ExtResource(\"1_sheet\")\n"
            << "normal_texture = ExtResource(\"2_normal\")\n\n";
    }
    out << "[sub_resource type=\"TileSetAtlasSource\" id=\"TileSetAtlasSource_sheet\"]\n"
        << "texture = " << (normals ? "SubResource(\"CanvasTexture_sheet\")" : "ExtResource(\"1_sheet\")") << "\n"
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
            // Isometric diamonds have the square's top-left corner at the top, and so on round
            const char* squareNames[4] = {"top_left_corner", "top_right_corner", "bottom_left_corner", "bottom_right_corner"};
            const char* diamondNames[4] = {"top_corner", "right_corner", "left_corner", "bottom_corner"};
            const char* const* names = set.isometric ? diamondNames : squareNames;
            out << tile << "terrain_set = 0\n" << tile << "terrain = " << godotTerrain(centreTerrain(c, n)) << "\n";
            for (int i = 0; i < 4; ++i)
                out << tile << "terrains_peering_bit/" << names[i] << " = " << godotTerrain(c.corners[i]) << "\n";
        } else if (cell.id != BLOB_EMPTY) {
            // Each texture drawn over the one below is a terrain; neighbours without it are left empty
            const int terrain = godotTerrain(set.blobTerrain(cell.id));
            const int mask = cell.id % BLOB_LAYER_STRIDE;
            const char* squareNames[8] = {"top_side", "top_right_corner", "right_side", "bottom_right_corner",
                                          "bottom_side", "bottom_left_corner", "left_side", "top_left_corner"};
            const char* diamondNames[8] = {"top_right_side", "right_corner", "bottom_right_side", "bottom_corner",
                                           "bottom_left_side", "left_corner", "top_left_side", "top_corner"};
            const char* const* names = set.isometric ? diamondNames : squareNames;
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
        << (set.isometric ? "tile_shape = 1\n" : "")
        << "tile_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n"
        << "terrain_set_0/mode = " << (corner ? 1 : set.kind == TileKind::Path ? 2 : 0) << "\n";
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
        << "  \"kind\": " << jsonString(tileKindName(set.kind)) << ",\n"
        << "  \"layered\": " << (set.layered ? "true" : "false") << ",\n"
        << "  \"projection\": " << jsonString(set.isometric ? "isometric" : "square") << ",\n"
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


namespace detail {

/** FNV-1a: stable ids for Unity and LDtk from names */
uint64_t stableHash(const std::string& text, uint64_t basis) {
    uint64_t h = basis;
    for (unsigned char c : text) {
        h ^= c;
        h *= 1099511628211ull;
    }
    // Mix the bits, as FNV alone leaves similar names with similar hashes
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
    return h;
}

std::string hexDigits(uint64_t value, int digits) {
    std::string out(digits, '0');
    for (int i = digits - 1; i >= 0; --i, value >>= 4)
        out[i] = "0123456789abcdef"[value & 15];
    return out;
}

/** A Unity GUID: 32 lowercase hex digits */
std::string unityGuid(const std::string& key) {
    return hexDigits(stableHash(key), 16) + hexDigits(stableHash(key, 0x9e3779b97f4a7c15ull), 16);
}

/** A UUID (version 4 layout) for LDtk */
std::string uuid(const std::string& key) {
    std::string h = unityGuid(key);
    h[12] = '4';
    h[16] = "89ab"[h[16] % 4];
    return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20);
}

/** A name with only letters, digits, '_' and '-' */
std::string fileSafe(const std::string& text) {
    std::string out;
    for (unsigned char c : text)
        out += std::isalnum(c) || c == '_' || c == '-' ? (char)c : '_';
    return out.empty() ? "terrain" : out;
}

/**
 * The neighbours a blob or path tile's mask asks for: sides always; diagonals only where both
 * sides beside them are the same terrain (otherwise they do not matter)
 */
std::vector<RuleNeighbour> blobNeighbours(int mask, bool path) {
    static const int offsets[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
    std::vector<RuleNeighbour> out;
    for (int i = 0; i < 8; ++i) {
        const bool diagonal = i % 2 == 1;
        if (diagonal && (path || !((mask >> (i - 1)) & 1) || !((mask >> ((i + 1) % 8)) & 1)))
            continue;
        out.push_back({offsets[i][0], offsets[i][1], ((mask >> i) & 1) != 0});
    }
    return out;
}

std::map<int, TileCells> tileCells(const std::vector<SheetCell>& cells) {
    std::map<int, TileCells> out;
    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        TileCells& tile = out[cell.id];
        if (cell.frame == 0)
            tile.variants.push_back(&cell);
        if (cell.variant == 0)
            tile.frames.push_back(&cell);
    }
    for (auto& [id, tile] : out) {
        std::sort(tile.variants.begin(), tile.variants.end(),
                  [](const SheetCell* a, const SheetCell* b) { return a->variant < b->variant; });
        std::sort(tile.frames.begin(), tile.frames.end(),
                  [](const SheetCell* a, const SheetCell* b) { return a->frame < b->frame; });
    }
    return out;
}

void checkRuleExport(const TileSet& set, Layout layout, const char* what) {
    if (set.isometric)
        throw std::invalid_argument(std::string(what) + " files are for square tiles, not isometric ones");
    if (layout == Layout::RpgMaker || layout == Layout::RpgMakerXp)
        throw std::invalid_argument(std::string("RPG Maker autotiles are drawn by RPG Maker; use another layout for ") +
                                    what);
}

} // namespace detail


std::vector<ExportFile> unityRuleTiles(const TileSet& set, Layout layout, const ExportInfo& info) {
    checkRuleExport(set, layout, "Unity");
    const bool corner = set.kind == TileKind::Corner;
    if (corner && set.terrains > 2)
        throw std::invalid_argument("Unity rule tiles only tell their own cells from others, so corner sets need two "
                                    "terrains; use the blob or paths layout for more");
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const std::map<int, TileCells> tiles = tileCells(cells);
    const std::string imageFile = fs::path(info.image).filename().string();
    const std::string textureGuid = unityGuid("texture/" + imageFile);

    // A sprite per tile, named <name>_<index>, with a unique non-zero 32-bit id
    std::map<const SheetCell*, int64_t> spriteIds;
    std::set<int64_t> used;
    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        int64_t id = (int32_t)(uint32_t)stableHash(imageFile + "/" + std::to_string(tileIndex(cell, grid)));
        while (id == 0 || used.count(id))
            id = (int32_t)(uint32_t)(id + 1);
        used.insert(id);
        spriteIds[&cell] = id;
    }
    auto spriteRef = [&](const SheetCell* cell) {
        return "{fileID: " + std::to_string(spriteIds.at(cell)) + ", guid: " + textureGuid + ", type: 3}";
    };

    std::vector<ExportFile> files;

    // The texture's import settings (Unity 2021.3's format; later versions upgrade it)
    int maxSize = 2048;
    while (maxSize < std::max(info.imageWidth, info.imageHeight) && maxSize < 16384)
        maxSize *= 2;
    std::ostringstream meta;
    meta << "fileFormatVersion: 2\n"
         << "guid: " << textureGuid << "\n"
         << "TextureImporter:\n"
         << "  internalIDToNameTable: []\n"
         << "  externalObjects: {}\n"
         << "  serializedVersion: 12\n"
         << "  mipmaps:\n"
         << "    mipMapMode: 0\n    enableMipMap: 0\n    sRGBTexture: 1\n    linearTexture: 0\n    fadeOut: 0\n"
         << "    borderMipMap: 0\n    mipMapsPreserveCoverage: 0\n    alphaTestReferenceValue: 0.5\n"
         << "    mipMapFadeDistanceStart: 1\n    mipMapFadeDistanceEnd: 3\n"
         << "  bumpmap:\n"
         << "    convertToNormalMap: 0\n    externalNormalMap: 0\n    heightScale: 0.25\n    normalMapFilter: 0\n"
         << "  isReadable: 0\n  streamingMipmaps: 0\n  streamingMipmapsPriority: 0\n  vTOnly: 0\n"
         << "  ignoreMasterTextureLimit: 0\n  grayScaleToAlpha: 0\n  generateCubemap: 6\n  cubemapConvolution: 0\n"
         << "  seamlessCubemap: 0\n  textureFormat: 1\n  maxTextureSize: " << maxSize << "\n"
         << "  textureSettings:\n"
         << "    serializedVersion: 2\n    filterMode: 0\n    aniso: 1\n    mipBias: 0\n    wrapU: 1\n    wrapV: 1\n"
         << "    wrapW: 1\n"
         << "  nPOTScale: 0\n  lightmap: 0\n  compressionQuality: 50\n  spriteMode: 2\n  spriteExtrude: 1\n"
         << "  spriteMeshType: 0\n  alignment: 0\n  spritePivot: {x: 0.5, y: 0.5}\n"
         << "  spritePixelsToUnits: " << set.tileWidth << "\n"
         << "  spriteBorder: {x: 0, y: 0, z: 0, w: 0}\n  spriteGenerateFallbackPhysicsShape: 1\n  alphaUsage: 1\n"
         << "  alphaIsTransparency: 1\n  spriteTessellationDetail: -1\n  textureType: 8\n  textureShape: 1\n"
         << "  singleChannelComponent: 0\n  flipbookRows: 1\n  flipbookColumns: 1\n  maxTextureSizeSet: 0\n"
         << "  compressionQualitySet: 0\n  textureFormatSet: 0\n  ignorePngGamma: 0\n  applyGammaDecoding: 0\n"
         << "  cookieLightType: 0\n"
         << "  platformSettings:\n"
         << "  - serializedVersion: 3\n    buildTarget: DefaultTexturePlatform\n    maxTextureSize: " << maxSize << "\n"
         << "    resizeAlgorithm: 0\n    textureFormat: -1\n    textureCompression: 0\n    compressionQuality: 50\n"
         << "    crunchedCompression: 0\n    allowsAlphaSplitting: 0\n    overridden: 0\n"
         << "    androidETC2FallbackOverride: 0\n    forceMaximumCompressionQuality_BC6H_BC7: 0\n"
         << "  spriteSheet:\n"
         << "    serializedVersion: 2\n"
         << "    sprites:\n";
    const std::string prefix = fs::path(imageFile).stem().string();
    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        const int x = info.padding + cell.column * (set.tileWidth + 2 * info.padding);
        const int top = info.padding + cell.row * (set.tileHeight + 2 * info.padding);
        meta << "    - serializedVersion: 2\n"
             << "      name: " << prefix << "_" << tileIndex(cell, grid) << "\n"
             << "      rect:\n"
             << "        serializedVersion: 2\n"
             << "        x: " << x << "\n"
             // Unity measures from the bottom of the image
             << "        y: " << info.imageHeight - top - set.tileHeight << "\n"
             << "        width: " << set.tileWidth << "\n"
             << "        height: " << set.tileHeight << "\n"
             << "      alignment: 0\n      pivot: {x: 0.5, y: 0.5}\n      border: {x: 0, y: 0, z: 0, w: 0}\n"
             << "      outline: []\n      physicsShape: []\n      tessellationDetail: 0\n      bones: []\n"
             << "      spriteID: " << unityGuid("sprite/" + imageFile + "/" + std::to_string(tileIndex(cell, grid)))
             << "\n      internalID: " << spriteIds.at(&cell) << "\n"
             << "      vertices: []\n      indices: \n      edges: []\n      weights: []\n";
    }
    meta << "    outline: []\n    physicsShape: []\n    bones: []\n"
         << "    spriteID: " << unityGuid("sheet/" + imageFile) << "\n"
         << "    internalID: 0\n    vertices: []\n    indices: \n    edges: []\n    weights: []\n"
         << "    secondaryTextures: []\n"
         << "    nameFileIdTable:\n";
    for (const SheetCell& cell : cells)
        if (cell.id != NO_TILE)
            meta << "      " << prefix << "_" << tileIndex(cell, grid) << ": " << spriteIds.at(&cell) << "\n";
    meta << "  spritePackingTag: \n  pSDRemoveMatte: 0\n  pSDShowRemoveMatteOption: 0\n  userData: \n"
         << "  assetBundleName: \n  assetBundleVariant: \n";
    files.push_back({imageFile + ".meta", meta.str()});

    // A rule tile per terrain
    struct Rule {
        int id;
        std::vector<RuleNeighbour> neighbours;
    };
    for (int t = 0; t < set.terrains; ++t) {
        std::vector<Rule> rules;
        if (corner) {
            // The cell is the tile's top-left corner; its neighbours right, below and diagonally
            // below hold the other corners (Unity's y is up)
            for (const SheetCell& cell : cells) {
                if (!paintable(set, cell) || cell.variant != 0)
                    continue;
                const CornerTile c = set.cornerTile(cell.id);
                if (c.corners[0] != t)
                    continue;
                rules.push_back({cell.id, {{1, 0, c.corners[1] == t}, {0, 1, c.corners[2] == t}, {1, 1, c.corners[3] == t}}});
            }
        } else if (t == 0) {
            // The gamemaker layout has no plain bottom tile: GameMaker draws it on a layer below
            if (tiles.count(BLOB_EMPTY))
                rules.push_back({BLOB_EMPTY, {}});
        } else if (!set.layered) {
            for (const SheetCell& cell : cells)
                if (paintable(set, cell) && cell.variant == 0 && cell.id != BLOB_EMPTY)
                    rules.push_back({cell.id, blobNeighbours(cell.id, set.kind == TileKind::Path)});
        } else {
            for (const SheetCell& cell : cells)
                if (paintable(set, cell) && cell.variant == 0 && cell.id != BLOB_EMPTY && set.blobTerrain(cell.id) == t)
                    rules.push_back({cell.id, blobNeighbours(cell.id % BLOB_LAYER_STRIDE, set.kind == TileKind::Path)});
        }
        if (rules.empty())
            continue;

        const std::string assetName = fileSafe(info.name) + "_" + fileSafe(info.terrainName(t));
        const int plain = plainTile(set, t);
        const TileCells& plainCells = tiles.at(tiles.count(plain) ? plain : rules[0].id);
        std::ostringstream asset;
        asset << "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\n"
              << "MonoBehaviour:\n"
              << "  m_ObjectHideFlags: 0\n  m_CorrespondingSourceObject: {fileID: 0}\n  m_PrefabInstance: {fileID: 0}\n"
              << "  m_PrefabAsset: {fileID: 0}\n  m_GameObject: {fileID: 0}\n  m_Enabled: 1\n  m_EditorHideFlags: 0\n"
              << "  m_Script: {fileID: 11500000, guid: 9d1514134bc4fbd41bb739b1b9a49231, type: 3}\n"
              << "  m_Name: " << assetName << "\n"
              << "  m_EditorClassIdentifier: \n"
              << "  m_DefaultSprite: " << spriteRef(plainCells.variants.at(0)) << "\n"
              << "  m_DefaultGameObject: {fileID: 0}\n"
              << "  m_DefaultColliderType: 0\n"
              << "  m_TilingRules:\n";
        for (size_t r = 0; r < rules.size(); ++r) {
            const TileCells& tile = tiles.at(rules[r].id);
            const bool animated = set.frames > 1, random = !animated && tile.variants.size() > 1;
            const std::vector<const SheetCell*>& sprites = animated ? tile.frames : tile.variants;
            asset << "  - m_Id: " << r << "\n"
                  << "    m_Sprites:\n";
            for (const SheetCell* sprite : random || animated ? sprites : std::vector<const SheetCell*>{sprites[0]})
                asset << "    - " << spriteRef(sprite) << "\n";
            // Animation speed multiplies the tile map's frame rate, 1 by default
            const double speed = animated ? info.frameRate : 1.0;
            asset << "    m_GameObject: {fileID: 0}\n"
                  << "    m_MinAnimationSpeed: " << speed << "\n"
                  << "    m_MaxAnimationSpeed: " << speed << "\n"
                  << "    m_PerlinScale: 0.5\n"
                  << "    m_Output: " << (animated ? 2 : random ? 1 : 0) << "\n"
                  << "    m_ColliderType: 0\n"
                  << "    m_RandomTransform: 0\n"
                  << "    m_Neighbors: ";
            // This = 1, NotThis = 2, as little-endian 32-bit hex
            for (const RuleNeighbour& n : rules[r].neighbours)
                asset << (n.same ? "01000000" : "02000000");
            asset << "\n    m_NeighborPositions:";
            if (rules[r].neighbours.empty())
                asset << " []";
            asset << "\n";
            for (const RuleNeighbour& n : rules[r].neighbours)
                asset << "    - {x: " << n.dx << ", y: " << -n.dy << ", z: 0}\n";
            asset << "    m_RuleTransform: 0\n";
        }
        files.push_back({assetName + ".asset", asset.str()});
        files.push_back({assetName + ".asset.meta",
                         "fileFormatVersion: 2\nguid: " + unityGuid("ruletile/" + imageFile + "/" + assetName) +
                             "\nNativeFormatImporter:\n  externalObjects: {}\n  mainObjectFileID: 11400000\n"
                             "  userData: \n  assetBundleName: \n  assetBundleVariant: \n"});
    }
    return files;
}


std::string ldtkProject(const TileSet& set, Layout layout, const ExportInfo& info, const std::vector<std::string>* level) {
    checkRuleExport(set, layout, "LDtk");
    const bool corner = set.kind == TileKind::Corner;
    if (!corner && set.terrains > 2)
        throw std::invalid_argument("LDtk rules for blob and path tiles need two terrains; use a corner layout (dual) "
                                    "for more");
    if (set.tileWidth != set.tileHeight)
        throw std::invalid_argument("LDtk needs square tiles");
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const std::map<int, TileCells> tiles = tileCells(cells);
    const int size = set.tileWidth, n = set.terrains;
    const std::string key = "ldtk/" + info.image;
    int nextUid = 1;
    const int tilesetUid = nextUid++, layerUid = nextUid++, levelUid = nextUid++;

    // LDtk numbers tiles row by row over the whole sheet, as tileIndex does
    auto tileRects = [&](int id) {
        std::ostringstream out;
        out << "[";
        const TileCells& tile = tiles.at(id);
        for (size_t v = 0; v < tile.variants.size(); ++v)
            out << (v ? "," : "") << "[" << tileIndex(*tile.variants[v], grid) << "]";
        return out.str() + "]";
    };
    auto identifier = [](const std::string& text) {
        std::string out;
        for (unsigned char c : text)
            out += std::isalnum(c) ? (char)c : '_';
        if (out.empty() || std::isdigit((unsigned char)out[0]))
            out = "T_" + out;
        return out;
    };
    // pattern: size x size values, row by row (y down); see LDtk's auto-layer rules
    std::map<int, int> ruleUids; // tile id -> uid of its rule
    auto rule = [&](int id, int patternSize, const std::vector<int>& pattern, int outOfBounds, int offset) {
        const int uid = nextUid++;
        ruleUids[id] = uid;
        std::ostringstream out;
        out << "{\"uid\":" << uid << ",\"active\":true,\"size\":" << patternSize << ",\"tileRectsIds\":" << tileRects(id)
            << ",\"alpha\":1,\"chance\":1,\"breakOnMatch\":true,\"pattern\":[";
        for (size_t i = 0; i < pattern.size(); ++i)
            out << (i ? "," : "") << pattern[i];
        out << "],\"flipX\":false,\"flipY\":false,\"xModulo\":1,\"yModulo\":1,\"xOffset\":0,\"yOffset\":0,"
            << "\"tileXOffset\":" << offset << ",\"tileYOffset\":" << offset << ","
            << "\"tileRandomXMin\":0,\"tileRandomXMax\":0,\"tileRandomYMin\":0,\"tileRandomYMax\":0,"
            << "\"checker\":\"None\",\"tileMode\":\"Single\",\"pivotX\":0,\"pivotY\":0,\"outOfBoundsValue\":"
            << outOfBounds << ",\"invalidated\":false,\"perlinActive\":false,\"perlinSeed\":" << (stableHash(key) % 9000000)
            << ",\"perlinScale\":0.2,\"perlinOctaves\":2}";
        return out.str();
    };
    auto group = [&](const std::string& name, const std::vector<std::string>& rules) {
        std::ostringstream out;
        out << "{\"uid\":" << nextUid++ << ",\"name\":" << jsonString(name)
            << ",\"color\":null,\"icon\":null,\"active\":true,\"isOptional\":false,\"usesWizard\":false,"
            << "\"requiredBiomeValues\":[],\"biomeRequirementMode\":0,\"rules\":[\n";
        for (size_t i = 0; i < rules.size(); ++i)
            out << "      " << rules[i] << (i + 1 < rules.size() ? ",\n" : "\n");
        return out.str() + "    ]}";
    };

    std::vector<std::string> groups;
    if (corner) {
        // A 3x3 pattern with the cell at its centre: the cell, the one right, the one below and
        // the one below right are the tile's corners, drawn half a tile right and down
        std::vector<std::string> rules;
        for (const SheetCell& cell : cells) {
            if (!paintable(set, cell) || cell.variant != 0)
                continue;
            const CornerTile c = set.cornerTile(cell.id);
            std::vector<int> pattern(9, 0);
            pattern[4] = c.corners[0] + 1;
            pattern[5] = c.corners[1] + 1;
            pattern[7] = c.corners[2] + 1;
            pattern[8] = c.corners[3] + 1;
            // Outside the level counts as more of the cell's own terrain
            rules.push_back(rule(cell.id, 3, pattern, c.corners[0] + 1, size / 2));
        }
        groups.push_back(group("Corners", rules));
    } else {
        if (tiles.count(BLOB_EMPTY)) // not in the gamemaker layout
            groups.push_back(group(info.terrainName(0), {rule(BLOB_EMPTY, 1, {1}, 1, 0)}));
        std::vector<std::string> rules;
        for (const SheetCell& cell : cells) {
            if (!paintable(set, cell) || cell.variant != 0 || cell.id == BLOB_EMPTY)
                continue;
            std::vector<int> pattern(9, 0);
            pattern[4] = 2;
            for (const RuleNeighbour& nb : blobNeighbours(cell.id, set.kind == TileKind::Path))
                pattern[(nb.dy + 1) * 3 + nb.dx + 1] = nb.same ? 2 : -2;
            rules.push_back(rule(cell.id, 3, pattern, 2, 0));
        }
        groups.push_back(group(info.terrainName(1), rules));
    }

    std::ostringstream values;
    for (int t = 0; t < n; ++t)
        values << (t ? "," : "") << "{\"value\":" << t + 1 << ",\"identifier\":" << jsonString(identifier(info.terrainName(t)))
               << ",\"color\":" << jsonString(set.has(plainTile(set, t)) ? hexColor(averageColor(set.image(plainTile(set, t))))
                                                                         : std::string("#808080"))
               << ",\"tile\":null,\"groupUid\":0}";

    // The level: 16 x 16 empty cells, or the given one with the tiles LDtk's rules put there
    // (LDtk keeps the tiles in the file and redraws them when the level is edited)
    int levelColumns = 16, levelRows = 16;
    std::string layerInstances;
    if (level) {
        levelColumns = (int)(*level)[0].size();
        levelRows = (int)level->size();
        auto valueAt = [&](int x, int y, int outside) {
            return x >= 0 && y >= 0 && x < levelColumns && y < levelRows ? levelTerrain((*level)[(size_t)y][(size_t)x]) + 1
                                                                       : outside;
        };
        std::ostringstream csv, autoTiles;
        bool firstTile = true;
        for (int y = 0; y < levelRows; ++y) {
            for (int x = 0; x < levelColumns; ++x) {
                const int value = valueAt(x, y, 0);
                if (value > n)
                    throw std::invalid_argument("The level has terrain " + std::to_string(value - 1) + ", which this set lacks");
                csv << (x || y ? "," : "") << value;
                int id = NO_TILE;
                if (corner) {
                    // Outside the level counts as more of the cell's own terrain
                    CornerTile tile;
                    tile.corners[0] = value - 1;
                    tile.corners[1] = valueAt(x + 1, y, value) - 1;
                    tile.corners[2] = valueAt(x, y + 1, value) - 1;
                    tile.corners[3] = valueAt(x + 1, y + 1, value) - 1;
                    id = set.cornerId(tile);
                } else if (value == 1) {
                    id = tiles.count(BLOB_EMPTY) ? BLOB_EMPTY : NO_TILE;
                } else {
                    // Outside the level counts as the top terrain
                    static const int offsets[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
                    int mask = 0;
                    for (int i = 0; i < 8; ++i)
                        mask |= (valueAt(x + offsets[i][0], y + offsets[i][1], 2) == 2 ? 1 : 0) << i;
                    id = set.kind == TileKind::Path ? mask & (BLOB_N | BLOB_E | BLOB_S | BLOB_W) : reduceBlobMask(mask);
                }
                if (id == NO_TILE || !ruleUids.count(id))
                    continue;
                const TileCells& tile = tiles.at(id);
                const SheetCell& cell = *tile.variants[positionHash(x, y) % tile.variants.size()];
                const int offset = corner ? size / 2 : 0;
                autoTiles << (firstTile ? "" : ",") << "{\"px\":[" << x * size + offset << "," << y * size + offset
                          << "],\"src\":[" << info.padding + cell.column * (size + 2 * info.padding) << ","
                          << info.padding + cell.row * (size + 2 * info.padding) << "],\"f\":0,\"t\":"
                          << tileIndex(cell, grid) << ",\"d\":[" << ruleUids[id] << "," << y * levelColumns + x
                          << "],\"a\":1}";
                firstTile = false;
            }
        }
        std::ostringstream instance;
        instance << "{\"__identifier\":" << jsonString(identifier(info.name)) << ",\"__type\":\"IntGrid\",\"__cWid\":"
                 << levelColumns << ",\"__cHei\":" << levelRows << ",\"__gridSize\":" << size
                 << ",\"__opacity\":1,\"__pxTotalOffsetX\":0,\"__pxTotalOffsetY\":0,\"__tilesetDefUid\":" << tilesetUid
                 << ",\"__tilesetRelPath\":" << jsonString(info.image) << ",\"iid\":" << jsonString(uuid(key + "/layer"))
                 << ",\"levelId\":" << levelUid << ",\"layerDefUid\":" << layerUid
                 << ",\"pxOffsetX\":0,\"pxOffsetY\":0,\"visible\":true,\"optionalRules\":[],\"intGridCsv\":["
                 << csv.str() << "],\"autoLayerTiles\":[" << autoTiles.str() << "],\"seed\":" << (stableHash(key) % 9000000)
                 << ",\"overrideTilesetUid\":null,\"gridTiles\":[],\"entityInstances\":[]}";
        layerInstances = instance.str();
    }
    const int levelCells = 16;
    std::ostringstream out;
    out << "{\n"
        << "  \"__header__\": {\"fileType\":\"LDtk Project JSON\",\"app\":\"LDtk\",\"doc\":\"https://ldtk.io/json\","
        << "\"schema\":\"https://ldtk.io/files/JSON_SCHEMA.json\",\"appAuthor\":\"Sebastien 'deepnight' Benard\","
        << "\"appVersion\":\"1.5.3\",\"url\":\"https://ldtk.io\"},\n"
        << "  \"iid\": " << jsonString(uuid(key)) << ",\n"
        << "  \"jsonVersion\": \"1.5.3\",\n"
        << "  \"appBuildId\": 473702,\n"
        << "  \"nextUid\": @NEXTUID@,\n"
        << "  \"identifierStyle\": \"Capitalize\",\n"
        << "  \"toc\": [],\n"
        << "  \"worldLayout\": \"Free\",\n"
        << "  \"worldGridWidth\": " << size * levelCells << ",\n"
        << "  \"worldGridHeight\": " << size * levelCells << ",\n"
        << "  \"defaultLevelWidth\": " << size * levelCells << ",\n"
        << "  \"defaultLevelHeight\": " << size * levelCells << ",\n"
        << "  \"defaultPivotX\": 0,\n  \"defaultPivotY\": 0,\n"
        << "  \"defaultGridSize\": " << size << ",\n"
        << "  \"defaultEntityWidth\": " << size << ",\n  \"defaultEntityHeight\": " << size << ",\n"
        << "  \"bgColor\": \"#40465B\",\n  \"defaultLevelBgColor\": \"#696A79\",\n"
        << "  \"minifyJson\": false,\n  \"externalLevels\": false,\n  \"exportTiled\": false,\n"
        << "  \"simplifiedExport\": false,\n  \"imageExportMode\": \"None\",\n  \"exportLevelBg\": true,\n"
        << "  \"pngFilePattern\": null,\n  \"backupOnSave\": false,\n  \"backupLimit\": 10,\n"
        << "  \"backupRelPath\": null,\n  \"levelNamePattern\": \"%world_Level_%idx\",\n  \"tutorialDesc\": null,\n"
        << "  \"customCommands\": [],\n  \"flags\": [],\n"
        << "  \"defs\": {\n"
        << "    \"layers\": [{\"__type\":\"IntGrid\",\"identifier\":" << jsonString(identifier(info.name))
        << ",\"type\":\"IntGrid\",\"uid\":" << layerUid << ",\"doc\":null,\"uiColor\":null,\"gridSize\":" << size
        << ",\"guideGridWid\":0,\"guideGridHei\":0,\"displayOpacity\":1,\"inactiveOpacity\":1,\"hideInList\":false,"
        << "\"hideFieldsWhenInactive\":true,\"canSelectWhenInactive\":true,\"renderInWorldView\":true,\"pxOffsetX\":0,"
        << "\"pxOffsetY\":0,\"parallaxFactorX\":0,\"parallaxFactorY\":0,\"parallaxScaling\":true,\"requiredTags\":[],"
        << "\"excludedTags\":[],\"autoTilesKilledByOtherLayerUid\":null,\"uiFilterTags\":[],\"useAsyncRender\":false,"
        << "\"intGridValues\":[" << values.str() << "],\"intGridValuesGroups\":[],\"autoRuleGroups\":[\n    ";
    for (size_t g = 0; g < groups.size(); ++g)
        out << (g ? ",\n    " : "") << groups[g];
    out << "\n    ],\"autoSourceLayerDefUid\":null,\"tilesetDefUid\":" << tilesetUid
        << ",\"tilePivotX\":0,\"tilePivotY\":0,\"biomeFieldUid\":null}],\n"
        << "    \"entities\": [],\n"
        << "    \"tilesets\": [{\"__cWid\":" << grid.columns << ",\"__cHei\":" << grid.rows
        << ",\"identifier\":" << jsonString(identifier(info.name)) << ",\"uid\":" << tilesetUid
        << ",\"relPath\":" << jsonString(info.image) << ",\"embedAtlas\":null,\"pxWid\":" << info.imageWidth
        << ",\"pxHei\":" << info.imageHeight << ",\"tileGridSize\":" << size << ",\"spacing\":" << 2 * info.padding
        << ",\"padding\":" << info.padding << ",\"tags\":[],\"tagsSourceEnumUid\":null,\"enumTags\":[],"
        << "\"customData\":[],\"savedSelections\":[],\"cachedPixelData\":null}],\n"
        << "    \"enums\": [],\n    \"externalEnums\": [],\n    \"levelFields\": []\n"
        << "  },\n"
        << "  \"levels\": [{\"identifier\":\"Level_0\",\"iid\":" << jsonString(uuid(key + "/level")) << ",\"uid\":"
        << levelUid << ",\"worldX\":0,\"worldY\":0,\"worldDepth\":0,\"pxWid\":" << size * levelColumns
        << ",\"pxHei\":" << size * levelRows << ",\"bgColor\":null,\"useAutoIdentifier\":true,\"fieldInstances\":[],"
        << "\"layerInstances\":[" << layerInstances << "],\"externalRelPath\":null,\"__neighbours\":[]}],\n"
        << "  \"worlds\": [],\n"
        << "  \"dummyWorldIid\": " << jsonString(uuid(key + "/world")) << "\n"
        << "}\n";
    std::string text = out.str();
    text.replace(text.find("@NEXTUID@"), 9, std::to_string(nextUid));
    return text;
}


} // namespace ct

/**
 * @file Export.cpp
 *
 * Export implementation file
 */
#include "Export.h"

#include <array>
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


/** The id of the tile that is all top texture, and of the one that is all bottom texture */
int fullTopTile(const TileSet& set) { return set.kind == TileKind::Corner ? 15 : 255; }
int fullBottomTile(const TileSet& set) { return set.kind == TileKind::Corner ? 0 : BLOB_EMPTY; }


struct SheetGrid {
    int columns, rows;
};

SheetGrid sheetGrid(const TileSet& set, Layout layout) {
    const LayoutInfo& info = layoutInfo(layout);
    return {info.columns * set.variants, info.rows};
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

} // namespace


std::string relativeImagePath(const fs::path& file, const fs::path& image) {
    fs::path folder = fs::absolute(file).parent_path();
    fs::path relative = fs::absolute(image).lexically_normal().lexically_relative(folder.lexically_normal());
    return (relative.empty() ? image : relative).generic_string();
}


std::string tiledTileset(const TileSet& set, Layout layout, const ExportInfo& info) {
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const bool corner = set.kind == TileKind::Corner;

    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<tileset version=\"1.10\" tiledversion=\"1.10.2\" name=\"" << xmlEscape(info.name) << "\" tilewidth=\""
        << set.tileWidth << "\" tileheight=\"" << set.tileHeight << "\" tilecount=\"" << grid.columns * grid.rows
        << "\" columns=\"" << grid.columns << "\">\n"
        << " <image source=\"" << xmlEscape(info.image) << "\" width=\"" << info.imageWidth << "\" height=\""
        << info.imageHeight << "\"/>\n"
        << " <wangsets>\n"
        << "  <wangset name=\"" << xmlEscape(info.name) << "\" type=\"" << (corner ? "corner" : "mixed")
        << "\" tile=\"" << findTile(cells, grid, fullTopTile(set)) << "\">\n";
    if (set.has(fullTopTile(set))) {
        out << "   <wangcolor name=\"" << xmlEscape(info.topName) << "\" color=\""
            << hexColor(averageColor(set.image(fullTopTile(set)))) << "\" tile=\""
            << findTile(cells, grid, fullTopTile(set)) << "\" probability=\"1\"/>\n";
    }
    if (corner) {
        out << "   <wangcolor name=\"" << xmlEscape(info.bottomName) << "\" color=\""
            << hexColor(averageColor(set.image(0))) << "\" tile=\"" << findTile(cells, grid, 0)
            << "\" probability=\"1\"/>\n";
    }

    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        // wangid order: top, top-right, right, bottom-right, bottom, bottom-left, left, top-left
        std::array<int, 8> wang{};
        if (corner) {
            auto color = [&](unsigned bit) { return (cell.id & (int)bit) ? 1 : 2; };
            wang = {0, color(CORNER_TR), 0, color(CORNER_BR), 0, color(CORNER_BL), 0, color(CORNER_TL)};
        } else {
            if (cell.id == BLOB_EMPTY || cell.id == 0)
                continue; // Tiled ignores a Wang id with nothing set
            // The blob neighbour bits are in the same clockwise order as Tiled's Wang ids
            for (int i = 0; i < 8; ++i)
                wang[i] = (cell.id >> i) & 1;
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
    const bool corner = set.kind == TileKind::Corner;

    std::ostringstream out;
    out << "[gd_resource type=\"TileSet\" load_steps=3 format=3]\n\n"
        << "[ext_resource type=\"Texture2D\" path=" << quoted(info.image) << " id=\"1_sheet\"]\n\n"
        << "[sub_resource type=\"TileSetAtlasSource\" id=\"TileSetAtlasSource_sheet\"]\n"
        << "texture = ExtResource(\"1_sheet\")\n"
        << "texture_region_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n";

    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        const std::string key = std::to_string(cell.column) + ":" + std::to_string(cell.row) + "/0";
        out << key << " = 0\n";
        if (corner) {
            // Terrain 0 is the top texture and terrain 1 the bottom texture. Godot only compares
            // the centre of the cells being painted, which always use the plain tiles, so the
            // centre of a transition tile is set to the texture with most corners.
            const unsigned corners[4] = {CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR};
            const char* names[4] = {"top_left_corner", "top_right_corner", "bottom_left_corner", "bottom_right_corner"};
            int topCorners = 0;
            for (unsigned c : corners)
                topCorners += (cell.id & (int)c) ? 1 : 0;
            out << key << "/terrain_set = 0\n" << key << "/terrain = " << (topCorners >= 2 ? 0 : 1) << "\n";
            for (int i = 0; i < 4; ++i)
                out << key << "/terrains_peering_bit/" << names[i] << " = " << ((cell.id & (int)corners[i]) ? 0 : 1)
                    << "\n";
        } else if (cell.id != BLOB_EMPTY) {
            // Terrain 0 is the top texture; neighbours without it are left empty (-1)
            const char* names[8] = {"top_side", "top_right_corner", "right_side", "bottom_right_corner",
                                    "bottom_side", "bottom_left_corner", "left_side", "top_left_corner"};
            out << key << "/terrain_set = 0\n" << key << "/terrain = 0\n";
            for (int i = 0; i < 8; ++i)
                if ((cell.id >> i) & 1)
                    out << key << "/terrains_peering_bit/" << names[i] << " = 0\n";
        }
    }

    auto godotColor = [](const std::array<double, 3>& rgb) {
        std::ostringstream c;
        c.precision(4);
        c << "Color(" << rgb[0] << ", " << rgb[1] << ", " << rgb[2] << ", 1)";
        return c.str();
    };
    out << "\n[resource]\n"
        << "tile_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n"
        << "terrain_set_0/mode = " << (corner ? 1 : 0) << "\n"
        << "terrain_set_0/terrain_0/name = " << quoted(info.topName) << "\n"
        << "terrain_set_0/terrain_0/color = " << godotColor(averageColor(set.image(fullTopTile(set)))) << "\n";
    if (corner) {
        out << "terrain_set_0/terrain_1/name = " << quoted(info.bottomName) << "\n"
            << "terrain_set_0/terrain_1/color = " << godotColor(averageColor(set.image(fullBottomTile(set)))) << "\n";
    }
    out << "sources/0 = SubResource(\"TileSetAtlasSource_sheet\")\n";
    return out.str();
}


std::string gameMakerAutoTile(const TileSet& set, Layout layout, const ExportInfo& info) {
    if (layout != Layout::GameMaker && layout != Layout::GameMaker16)
        throw std::invalid_argument("GameMaker auto tiles need the gamemaker or gamemaker16 layout");
    const std::vector<SheetCell> cells = sheetCells(set, layout); // in template order
    const SheetGrid grid = sheetGrid(set, layout);

    std::string tiles;
    for (const SheetCell& cell : cells)
        tiles += std::to_string(tileIndex(cell, grid)) + ",";
    const char* templateName = layout == Layout::GameMaker ? "47-tile" : "16-tile";

    std::ostringstream out;
    out << "GameMaker auto tile set for " << info.image << " (" << templateName << " template)\n"
        << "\n"
        << "1. Import " << info.image << " as a sprite.\n"
        << "2. Create a tile set from the sprite with tile width " << set.tileWidth << " and tile height "
        << set.tileHeight << ", and no offset or separation.\n"
        << "3. Add an auto tile set to it using the " << templateName << " template. The tiles are already\n"
        << "   in template order: slot n is tile n + 1 (tile 0 is GameMaker's empty tile).\n"
        << "   To skip assigning them by hand, close GameMaker, open the tile set's .yy file\n"
        << "   (tilesets/<name>/<name>.yy) in a text editor, and replace the \"tiles\" list of the\n"
        << "   auto tile set with:\n"
        << "\n"
        << "   \"tiles\":[" << tiles << "],\n"
        << "\n"
        << "   Or, if the file has no auto tile set yet, replace \"autoTileSets\":[], with the line\n"
        << "   for your GameMaker version:\n"
        << "\n"
        << "   GameMaker 2024 and later:\n"
        << "   \"autoTileSets\":[{\"$GMAutoTileSet\":\"\",\"%Name\":\"autotile_1\",\"closed_edge\":false,"
        << "\"name\":\"autotile_1\",\"resourceType\":\"GMAutoTileSet\",\"resourceVersion\":\"2.0\",\"tiles\":["
        << tiles << "],},],\n"
        << "\n"
        << "   GameMaker Studio 2.3:\n"
        << "   \"autoTileSets\":[{\"tiles\":[" << tiles << "],\"closed_edge\":false,\"resourceVersion\":\"1.0\","
        << "\"name\":\"autotile_1\",\"tags\":[],\"resourceType\":\"GMAutoTileSet\",},],\n"
        << "\n"
        << "4. Paint with the auto tile in a tile layer. "
        << (layout == Layout::GameMaker
                ? "Painted cells are the top texture; leave a tile layer of\n   the plain bottom texture underneath for the rest.\n"
                : "The brush paints the top texture over the bottom texture.\n");
    return out.str();
}


std::string gml1Script(const TileSet& set, Layout layout, const std::string& scriptName) {
    if (layout != Layout::Blob && layout != Layout::GameMaker)
        throw std::invalid_argument("The GameMaker 1 script needs the blob or gamemaker layout");
    if (set.variants > 1)
        throw std::invalid_argument("The GameMaker 1 script uses one variant");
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
        << "            tile_add(bg, (cell mod " << grid.columns << ") * tw, (cell div " << grid.columns
        << ") * th, tw, th, ox + i * tw, oy + j * th, d);\n"
        << "        }\n"
        << "    }\n"
        << "}\n";
    return out.str();
}

} // namespace ct

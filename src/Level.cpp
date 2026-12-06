/**
 * @file Level.cpp
 *
 * Level implementation file
 */
#include "Level.h"

#include <cstdint>
#include <map>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "ExportDetail.h"

namespace ct {

using namespace detail;

namespace {

/** The frame-0 sheet cell of every tile id and variant */
std::map<std::pair<int, int>, const SheetCell*> cellsById(const std::vector<SheetCell>& cells) {
    std::map<std::pair<int, int>, const SheetCell*> out;
    for (const SheetCell& cell : cells)
        if (cell.id != NO_TILE && cell.frame == 0)
            out.emplace(std::make_pair(cell.id, cell.variant), &cell);
    return out;
}

/**
 * The sheet cell that draws a map tile, or null for the plain lowest terrain of a layout without
 * it (gamemaker: cells of it are left empty, for a layer below)
 */
const SheetCell* cellFor(const std::map<std::pair<int, int>, const SheetCell*>& cells, const MapTile& tile) {
    auto found = cells.find({tile.id, tile.variant});
    if (found == cells.end() && tile.id == BLOB_EMPTY)
        return nullptr;
    if (found == cells.end())
        throw std::invalid_argument("The level needs tile " + std::to_string(tile.id) +
                                    ", which this layout leaves out; use another layout (dual has every corner tile)");
    return found->second;
}

void checkLevel(Layout layout) {
    if (layout == Layout::RpgMaker || layout == Layout::RpgMakerXp)
        throw std::invalid_argument("RPG Maker builds its maps from the autotile itself; use another layout for levels");
}

/** The name of map layer l: the tiles, or for layered sets each terrain */
std::string layerName(const TileSet& set, const ExportInfo& info, size_t l) {
    if (!set.layered)
        return info.name;
    return info.terrainName((int)l);
}

} // namespace


int levelTerrain(char c) {
    return c == '.' || c == ' ' ? 0 : (c >= '0' && c <= '9') ? c - '0' : 1;
}


LevelGrid parseLevel(const std::string& text) {
    LevelGrid level;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        level.push_back(line);
    }
    if (level.size() < 2 || level[0].size() < 2)
        throw std::invalid_argument("A level needs at least two rows of two");
    for (const std::string& row : level)
        if (row.size() != level[0].size())
            throw std::invalid_argument("The rows of a level must all be the same length");
    return level;
}


std::string levelText(const LevelGrid& level) {
    std::string out;
    for (const std::string& row : level) {
        for (char c : row)
            out += (char)('0' + levelTerrain(c));
        out += '\n';
    }
    return out;
}


std::string tiledMap(const TileSet& set, Layout layout, const ExportInfo& info, const LevelGrid& level,
                     const std::string& tilesetPath) {
    checkLevel(layout);
    const MapTiles tiles = mapTiles(set, level);
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const auto byId = cellsById(cells);

    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<map version=\"1.10\" tiledversion=\"1.10.2\" orientation=\"" << (set.isometric ? "isometric" : "orthogonal")
        << "\" renderorder=\"right-down\" width=\"" << tiles.columns << "\" height=\"" << tiles.rows << "\" tilewidth=\""
        << set.tileWidth << "\" tileheight=\"" << set.tileHeight << "\" infinite=\"0\" nextlayerid=\""
        << tiles.layers.size() + 1 << "\" nextobjectid=\"1\">\n"
        << " <tileset firstgid=\"1\" source=\"" << xmlEscape(tilesetPath) << "\"/>\n";
    for (size_t l = 0; l < tiles.layers.size(); ++l) {
        out << " <layer id=\"" << l + 1 << "\" name=\"" << xmlEscape(layerName(set, info, l)) << "\" width=\""
            << tiles.columns << "\" height=\"" << tiles.rows << "\">\n  <data encoding=\"csv\">\n";
        for (int row = 0; row < tiles.rows; ++row) {
            for (int column = 0; column < tiles.columns; ++column) {
                const MapTile& tile = tiles.layers[l][(size_t)(row * tiles.columns + column)];
                // Tiled's global ids count the tile set's tiles from 1; 0 is no tile
                const SheetCell* cell = tile.id == NO_TILE ? nullptr : cellFor(byId, tile);
                out << (cell ? tileIndex(*cell, grid) + 1 : 0);
                if (row + 1 < tiles.rows || column + 1 < tiles.columns)
                    out << ",";
            }
            out << "\n";
        }
        out << "</data>\n </layer>\n";
    }
    out << "</map>\n";
    return out.str();
}


std::string godotScene(const TileSet& set, Layout layout, const ExportInfo& info, const LevelGrid& level,
                       const std::string& tileSetPath) {
    checkLevel(layout);
    const MapTiles tiles = mapTiles(set, level);
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const auto byId = cellsById(cells);

    auto nodeName = [](std::string name) {
        // Node names cannot hold . : @ / " %
        for (char& c : name)
            if (c == '.' || c == ':' || c == '@' || c == '/' || c == '"' || c == '%')
                c = '_';
        return name.empty() ? std::string("Tiles") : name;
    };
    std::ostringstream out;
    out << "[gd_scene load_steps=2 format=3]\n\n"
        << "[ext_resource type=\"TileSet\" path=" << quoted(tileSetPath) << " id=\"1_tiles\"]\n\n"
        << "[node name=" << quoted(nodeName(info.name)) << " type=\"Node2D\"]\n";
    for (size_t l = 0; l < tiles.layers.size(); ++l) {
        // TileMapLayer's tile_map_data: a 16-bit format number (0), then 12 bytes per cell, all
        // little-endian 16-bit: x, y, source id, atlas column, atlas row, alternative
        std::vector<uint8_t> data = {0, 0};
        auto put = [&](int value) {
            data.push_back((uint8_t)(value & 0xff));
            data.push_back((uint8_t)((value >> 8) & 0xff));
        };
        for (int row = 0; row < tiles.rows; ++row) {
            for (int column = 0; column < tiles.columns; ++column) {
                const MapTile& tile = tiles.layers[l][(size_t)(row * tiles.columns + column)];
                if (tile.id == NO_TILE)
                    continue;
                const SheetCell* cell = cellFor(byId, tile);
                if (!cell)
                    continue;
                int x = column, y = row;
                if (set.isometric) {
                    // Godot's isometric tile sets stack rows half a tile apart, every other row
                    // half a tile right; the diamond at column c, row r of the map is there
                    const int across = column - row;
                    x = across >= 0 ? across / 2 : -((-across + 1) / 2);
                    y = column + row;
                }
                put(x);
                put(y);
                put(0);
                put(cell->column);
                put(cell->row);
                put(0);
            }
        }
        out << "\n[node name=" << quoted(nodeName(layerName(set, info, l))) << " type=\"TileMapLayer\" parent=\".\"]\n"
            << "tile_map_data = PackedByteArray(";
        for (size_t i = 0; i < data.size(); ++i)
            out << (i ? ", " : "") << (int)data[i];
        out << ")\n"
            << "tile_set = ExtResource(\"1_tiles\")\n";
    }
    return out.str();
}


std::string gmlLevel(const LevelGrid& level, const std::string& name, bool gm1) {
    const size_t width = level[0].size(), height = level.size();
    std::string digits;
    for (const std::string& row : level)
        for (char c : row)
            digits += (char)('0' + levelTerrain(c));
    std::ostringstream out;
    if (gm1) {
        out << "/// " << name << "()\n"
            << "// Generated by connected-textures: returns a ds_grid (" << width << " x " << height
            << ") of the level's terrain numbers,\n"
            << "// for the tile placing script. Destroy it with ds_grid_destroy when done.\n"
            << "var w, h, terrains, grid, i, j;\n"
            << "w = " << width << ";\n"
            << "h = " << height << ";\n"
            << "terrains = \"" << digits << "\";\n"
            << "grid = ds_grid_create(w, h);\n"
            << "for (j = 0; j < h; j += 1) {\n"
            << "    for (i = 0; i < w; i += 1) {\n"
            << "        ds_grid_set(grid, i, j, real(string_char_at(terrains, j * w + i + 1)));\n"
            << "    }\n"
            << "}\n"
            << "return grid;\n";
    } else {
        out << "// Generated by connected-textures: the painted level.\n\n"
            << "/// @func " << name << "()\n"
            << "/// @desc A ds_grid (" << width << " x " << height
            << ") of the level's terrain numbers, for the place function.\n"
            << "///       Destroy it with ds_grid_destroy when done.\n"
            << "/// @returns {Id.DsGrid}\n"
            << "function " << name << "() {\n"
            << "    var _w = " << width << ", _h = " << height << ";\n"
            << "    var _terrains = \"" << digits << "\";\n"
            << "    var _grid = ds_grid_create(_w, _h);\n"
            << "    for (var _j = 0; _j < _h; _j++) {\n"
            << "        for (var _i = 0; _i < _w; _i++) {\n"
            << "            _grid[# _i, _j] = ord(string_char_at(_terrains, _j * _w + _i + 1)) - 48;\n"
            << "        }\n"
            << "    }\n"
            << "    return _grid;\n"
            << "}\n";
    }
    return out.str();
}

} // namespace ct

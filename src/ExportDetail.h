/**
 * @file ExportDetail.h
 *
 * Helpers shared by the engine file writers (Export.cpp, Level.cpp, Package.cpp)
 */
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Export.h"
#include "TileSet.h"

namespace ct::detail {

std::string xmlEscape(const std::string& text);
/** A string in double quotes, with quotes and backslashes escaped (Godot resources) */
std::string quoted(const std::string& text);
std::string jsonString(const std::string& text);

/** Average colour of a tile as RGB in [0, 1], for terrain colours in editors */
std::array<double, 3> averageColor(const Image& image);
std::string hexColor(const std::array<double, 3>& rgb);

/** The tile that is all terrain t, or NO_TILE */
int plainTile(const TileSet& set, int t);

struct SheetGrid {
    int columns, rows;
    int blockColumns; ///< tiles between a tile and its next frame
};
SheetGrid sheetGrid(const TileSet& set, Layout layout);
/** Index of a sheet cell's tile, counting row by row */
int tileIndex(const SheetCell& cell, const SheetGrid& grid);
/** Sheet index of the first cell holding a tile id, or -1 */
int findTile(const std::vector<SheetCell>& cells, const SheetGrid& grid, int id);
/** Whether a tile takes part in terrain painting: a first-frame tile with the first crossings */
bool paintable(const TileSet& set, const SheetCell& cell);

/** FNV-1a with extra mixing: stable ids from names */
uint64_t stableHash(const std::string& text, uint64_t basis = 14695981039346656037ull);
std::string hexDigits(uint64_t value, int digits);
/** 32 lowercase hex digits made from a key */
std::string unityGuid(const std::string& key);
/** A UUID (version 4 layout) made from a key */
std::string uuid(const std::string& key);
/** A name with only letters, digits, '_' and '-' */
std::string fileSafe(const std::string& text);

/** A neighbour that a rule checks: offset (y down) and whether it must hold the same terrain */
struct RuleNeighbour {
    int dx, dy;
    bool same;
};
/** The neighbours a blob or path tile's mask asks for (diagonals only where both sides are the same) */
std::vector<RuleNeighbour> blobNeighbours(int mask, bool path);

/** Tiles of a set grouped by id: the first-frame cell of each variant, and each frame of the first variant */
struct TileCells {
    std::vector<const SheetCell*> variants, frames;
};
std::map<int, TileCells> tileCells(const std::vector<SheetCell>& cells);

} // namespace ct::detail

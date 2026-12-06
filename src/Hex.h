/**
 * @file Hex.h
 *
 * Hexagonal tiles: pointy-top hexagons in rows, every odd row moved right by half a tile (Godot's
 * stacked hexagon layout). Like blob tiles, a tile is a cell of a map; its terrain shows up to its
 * own edges where a neighbour has it too, and stops short of the edges where a neighbour is lower,
 * so the lowest terrain's plain tile fits beside any tile. Each of the six sides is open or
 * closed: 64 tiles a terrain above the lowest. With three or more terrains, each terrain's tiles
 * lie over transparency, to be stacked in layers over the plain lowest terrain.
 *
 * The textures are laid on the hexagons' lattice (sheared a little: hexagon rows are not a
 * texture's height apart), so every tile matches its neighbours wherever it lies.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Export.h"
#include "Image.h"

namespace ct {

/** Neighbour bits of a hexagonal tile, clockwise from the east */
enum HexSide : int { HEX_E = 1, HEX_SE = 2, HEX_SW = 4, HEX_W = 8, HEX_NW = 16, HEX_NE = 32 };

constexpr int HEX_MASKS = 64;

struct HexOptions {
    double blend = 0.08;     ///< how far blending reaches from the seam, in tile widths
    double roughness = 0.09; ///< how far the seams wander, in tile widths
    int variants = 1;
    uint64_t seed = 0;
};

struct HexSet {
    int terrains = 2;
    bool layered = false;   ///< three or more terrains: each over transparency
    int variants = 1;
    int tileWidth = 0;      ///< the texture width
    int tileHeight = 0;     ///< about 2 / sqrt(3) times the width, a multiple of 4
    /** tiles[variant][terrain - 1][mask]; plain[variant] is the lowest terrain */
    std::vector<std::vector<std::vector<Image>>> tiles;
    std::vector<Image> plain;

    /** A tile: terrain from 1, or terrain 0 for the plain lowest terrain */
    const Image& tile(int variant, int terrain, int mask) const;
};

/**
 * Makes hexagonal tiles from textures of one size, lowest terrain first; an empty image is a
 * transparent terrain. The width must be even and at least 8 pixels.
 */
HexSet generateHexSet(const std::vector<Image>& terrains, const HexOptions& options);

/** A tile's place in the sheet */
struct HexCell {
    int column = 0, row = 0;
    int variant = 0;
    int terrain = 0;  ///< 0 for the plain lowest terrain
    int mask = 0;
};

/**
 * The sheet's cells: eight columns; for each variant a row with the plain tile, then eight rows
 * of the 64 masks (mask = row * 8 + column) for each terrain above the lowest
 */
std::vector<HexCell> hexSheetCells(const HexSet& set);
Image composeHexSheet(const HexSet& set, int padding = 0);

/** The neighbour mask of cell (column, row) of a map for terrain t: neighbours with t or higher */
int hexMask(const std::vector<std::string>& grid, int column, int row, int terrain);

/** Draws a map: rows of terrain digits, one per cell (see renderMap) */
Image renderHexMap(const HexSet& set, const std::vector<std::string>& grid);

/** The map the preview draws */
std::vector<std::string> hexPreviewGrid(const HexSet& set);

/** A description of every tile, like sheetJson (kind "hex", neighbours as HexSide bits) */
std::string hexJson(const HexSet& set, const ExportInfo& info);

/**
 * A Godot 4 TileSet with hexagon tiles and a terrain set that matches sides; each terrain above
 * the lowest is a terrain, painted over the plain lowest tile (as for blob tiles)
 */
std::string godotHexTileset(const HexSet& set, const ExportInfo& info);

} // namespace ct

/**
 * @file Scripts.h
 *
 * Scripts for game engines that place connected tiles from a map of terrains at runtime (and in
 * the Godot editor), including what engines' own autotiling cannot do: several terrains in one
 * dual grid, varied seam crossings and random variants
 */
#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "TileSet.h"

namespace ct {

/**
 * How to find the sheet tile for a corner tile without searching: the tiles of each corner index
 * are consecutive, so a tile is base[corner index] plus its crossings as digits (base
 * `crossings`, one digit per crossed edge in the order top, right, bottom, left)
 */
struct CornerPlacement {
    std::vector<int> base;      ///< per corner index: position of its first tile in `tiles`
    std::vector<int> columns;   ///< per tile: sheet column in the first block, or -1 if not in the layout
    std::vector<int> rows;      ///< per tile: sheet row
    int blockColumns = 0;       ///< columns between one variant's block and the next
};

/** The placement table of a corner tile set in a layout */
CornerPlacement cornerPlacement(const TileSet& set, Layout layout);


/**
 * A GDScript (Godot 4.3+) for a TileMapLayer that draws the tile set as a dual grid: terrains are
 * painted with the plain tiles on another layer, and this layer, half a tile up and left, draws
 * the connected tiles between them, picking crossings and variants from each edge's and cell's
 * position. It updates whenever the painted layer changes, in the editor too. For corner tile sets.
 *
 * @throws std::invalid_argument for blob and path tile sets (use Godot's terrains for those)
 */
std::string godotScript(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * GML functions (GameMaker Studio 2.3 and later) that fill a tile map from a ds_grid of terrain
 * numbers: corner tile sets read the grid as map points with a tile between every four, blob
 * and path tile sets read it as cells (layered sets one terrain at a time). Picks crossings and variants
 * from each edge's and cell's position.
 *
 * @param prefix start of the functions' names
 */
std::string gmlScript(const TileSet& set, Layout layout, const std::string& prefix, const ExportInfo& info);


/**
 * A GameMaker 1.x script that adds tiles with tile_add for a ds_grid: blob and path tile sets
 * (blob, gamemaker and paths layouts) read the grid as cells of 0 and 1; corner tile sets read it as map points of
 * terrain numbers, with a tile between every four
 *
 * @param scriptName name of the script resource the code is meant for
 * @throws std::invalid_argument for sets the script cannot place (several frames, layered sets)
 */
std::string gml1Script(const TileSet& set, Layout layout, const std::string& scriptName, int padding = 0);

} // namespace ct

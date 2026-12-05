/**
 * @file Export.h
 *
 * Tile set descriptions for game engines and map editors, so a generated sheet can be used for
 * autotiling without assigning tiles by hand
 */
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "TileSet.h"

namespace ct {

namespace fs = std::filesystem;


/**
 * What the exported files refer to
 */
struct ExportInfo {
    std::string name = "terrain";          ///< name of the tile set
    std::vector<std::string> terrainNames; ///< a name per terrain, lowest first; missing = "terrain N"
    std::string image;                     ///< path of the sheet image, as written into the file
    int imageWidth = 0;
    int imageHeight = 0;
    double frameRate = 8.0;                ///< animation frames per second
    int padding = 0;                       ///< pixels around every tile in the sheet (see composeSheet)

    /** The name of terrain t */
    std::string terrainName(int t) const;
};


/**
 * The path to write into an exported file so that it finds `image` from `file`'s folder:
 * relative, with forward slashes
 */
std::string relativeImagePath(const fs::path& file, const fs::path& image);


/**
 * A Tiled tile set (.tsx) for the sheet, with a Wang set for automatic terrain painting: a corner
 * set for corner tiles, with a colour per terrain (the highest first), or a mixed set for blob
 * tiles. Variants become alternatives that Tiled picks at random, and frames become tile
 * animations. Tiles for other crossings than the first are left out of the Wang set (Tiled cannot
 * keep neighbours' crossings in step). Tiled cannot mark a blob tile with no neighbours, so the
 * isolated tile and the plain bottom tile are left out too.
 */
std::string tiledTileset(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * A Godot 4 TileSet resource (.tres) with a terrain set: "Match Corners" for corner tiles, with
 * a terrain for each texture (the highest first), or "Match Corners and Sides" for blob tiles,
 * with a terrain for each texture drawn over the one below. Variants become alternatives with
 * equal probability, and frames become tile animations. As in Tiled, only tiles with the first
 * crossing on every edge take part in terrain painting.
 */
std::string godotTileset(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * Instructions and the "autoTileSets" entry of a GameMaker tile set (.yy), for the gamemaker
 * and gamemaker16 layouts. Layered sets get an auto tile per terrain.
 *
 * @throws std::invalid_argument for other layouts
 */
std::string gameMakerAutoTile(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * A description of the sheet as JSON, for custom engines and tools: the tile size and sheet
 * layout, and for every tile its position, id, variant and frame, plus its corner terrains and
 * edge crossings (corner tiles) or neighbours and terrain (blob tiles)
 */
std::string sheetJson(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * A GameMaker 1.x script (GML) that places tiles for a ds_grid of cells with tile_add, choosing
 * the blob tile for each cell from its neighbours. For the blob and gamemaker layouts.
 *
 * @param scriptName name of the script resource the code is meant for
 * @throws std::invalid_argument for other layouts
 */
std::string gml1Script(const TileSet& set, Layout layout, const std::string& scriptName, int padding = 0);

} // namespace ct

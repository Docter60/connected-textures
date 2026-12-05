/**
 * @file Export.h
 *
 * Tile set descriptions for game engines and map editors, so a generated sheet can be used for
 * autotiling without assigning tiles by hand
 */
#pragma once

#include <filesystem>
#include <string>

#include "TileSet.h"

namespace ct {

namespace fs = std::filesystem;


/**
 * What the exported files refer to
 */
struct ExportInfo {
    std::string name = "terrain";      ///< name of the tile set
    std::string topName = "top";       ///< name of the top texture's terrain
    std::string bottomName = "bottom"; ///< name of the bottom texture's terrain
    std::string image;                 ///< path of the sheet image, as written into the file
    int imageWidth = 0;
    int imageHeight = 0;
};


/**
 * The path to write into an exported file so that it finds `image` from `file`'s folder:
 * relative, with forward slashes
 */
std::string relativeImagePath(const fs::path& file, const fs::path& image);


/**
 * A Tiled tile set (.tsx) for the sheet, with a Wang set for automatic terrain painting: a corner
 * set for corner tiles, or a mixed set for blob tiles. Variants become alternatives that Tiled
 * picks at random. Tiled cannot mark a blob tile with no neighbours, so the isolated tile and the
 * plain bottom tile are left out of the Wang set.
 */
std::string tiledTileset(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * A Godot 4 TileSet resource (.tres) with a terrain set: "Match Corners" for corner tiles, with
 * a terrain for each texture, or "Match Corners and Sides" for blob tiles, with the top texture
 * as the terrain. Variants become alternatives with equal probability.
 */
std::string godotTileset(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * Instructions and the "autoTileSets" entry of a GameMaker tile set (.yy), for the gamemaker
 * and gamemaker16 layouts
 *
 * @throws std::invalid_argument for other layouts
 */
std::string gameMakerAutoTile(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * A GameMaker 1.x script (GML) that places tiles for a ds_grid of cells with tile_add, choosing
 * the blob tile for each cell from its neighbours. For the blob and gamemaker layouts.
 *
 * @param scriptName name of the script resource the code is meant for
 * @throws std::invalid_argument for other layouts
 */
std::string gml1Script(const TileSet& set, Layout layout, const std::string& scriptName);

} // namespace ct

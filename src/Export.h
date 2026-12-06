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
    /** Path of a normal map sheet (NORMAL_LAYER), as written into the file; Godot lights with it */
    std::string normalImage;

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
 * set for corner tiles, with a colour per terrain (the highest first), a mixed set for blob
 * tiles, or an edge set for path tiles. Variants become alternatives that Tiled picks at random, and frames become tile
 * animations. Tiles for other crossings than the first are left out of the Wang set (Tiled cannot
 * keep neighbours' crossings in step). Tiled cannot mark a blob tile with no neighbours, so the
 * isolated tile and the plain bottom tile are left out too.
 */
std::string tiledTileset(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * A Godot 4 TileSet resource (.tres) with a terrain set: "Match Corners" for corner tiles, with
 * a terrain for each texture (the highest first), or "Match Corners and Sides" for blob tiles
 * ("Match Sides" for path tiles), with a terrain for each texture drawn over the one below. Variants become alternatives with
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


/** A file to write: a path relative to the sheet's folder, and its text */
struct ExportFile {
    std::string path;
    std::string text;
};


/**
 * Unity rule tiles (the RuleTile of the 2D Tilemap Extras package): the sheet's import settings,
 * <image>.meta, which slice it into a sprite per tile, and a RuleTile asset per terrain,
 * <name>_<terrain>.asset, with its .meta. Put them all in the Assets folder beside the sheet.
 *
 * Blob and path sets: paint each cell with its terrain's rule tile; a rule tile picks its sprite
 * by which neighbours hold the same rule tile. Layered sets need a tile map per terrain, each
 * painted with that terrain where the cell's terrain is that or higher, stacked in order.
 * Corner sets (two terrains): paint every cell with one of the two rule tiles on a tile map whose
 * Tile Anchor is (1, 0, 0), so that each cell draws the tile of its bottom-right corner (a dual
 * grid). Variants become random sprites and frames an animation (of the first variant, when there
 * are both). The gamemaker layout has no plain bottom tile, so there the bottom terrain needs a
 * tile map of its own below. Unity ids are made from the names, so give different sheets
 * different names.
 *
 * @throws std::invalid_argument for isometric and RPG Maker sets, and corner sets of more than
 *         two terrains (rule tiles only tell their own cells from others)
 */
std::vector<ExportFile> unityRuleTiles(const TileSet& set, Layout layout, const ExportInfo& info);


/**
 * An LDtk project (.ldtk, LDtk 1.5) with the sheet as a tile set and an IntGrid layer whose
 * auto-layer rules paint it: value t + 1 is terrain t. Corner sets draw each cell's tile at the
 * cell's bottom-right corner (half a tile off, a dual grid), from the cell and its neighbours to
 * the right and below, so the half tile along the level's top and left edges stays empty. Blob and
 * path sets (two terrains) draw a tile per cell (cells of the bottom terrain stay empty in the
 * gamemaker layout, which has no plain tile for them). Variants are picked at random; LDtk has no
 * animated tiles, so only the first frame is used.
 *
 * With a level (see Level.h), the project's level is that one, painted, with the tiles LDtk's
 * rules put there; otherwise it is 16 x 16 empty cells.
 *
 * @throws std::invalid_argument for isometric and RPG Maker sets, tiles that are not square, and
 *         blob and path sets of more than two terrains
 */
std::string ldtkProject(const TileSet& set, Layout layout, const ExportInfo& info,
                        const std::vector<std::string>* level = nullptr);


} // namespace ct

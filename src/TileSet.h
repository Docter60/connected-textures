/**
 * @file TileSet.h
 *
 * Generates a set of connected tiles from two textures and arranges them in sheets
 */
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Blend.h"
#include "Decorate.h"
#include "Image.h"
#include "TileGradient.h"

namespace ct {

/**
 * How tiles are chosen for a map
 */
enum class TileKind {
    /**
     * Each tile is drawn between four map points ("dual grid"); its id is the corner mask of the
     * points that are top texture (CORNER_TL = 1, CORNER_TR = 2, CORNER_BL = 4, CORNER_BR = 8).
     */
    Corner,

    /**
     * Each tile fills one map cell of top texture ("blob" or 47-tile autotiling); cells of bottom
     * texture use the plain BLOB_EMPTY tile. A tile's id is the mask of its neighbouring cells
     * that are top texture (BLOB_N, BLOB_NE, ...), where a diagonal only counts when both cells
     * beside it are top texture, which leaves 47 tiles. Needs an even tile width and height.
     */
    Blob,

    /**
     * Each tile fills one map cell of top texture and joins the cells beside it, not those on a
     * diagonal: paths, roads and rivers ("Match Sides" autotiling). The 16 tiles are blob tiles
     * with side neighbours only (ids BLOB_N, BLOB_E, BLOB_S and BLOB_W combined); cells of bottom
     * texture use the plain BLOB_EMPTY tile. Needs an even tile width and height.
     */
    Path,
};


/** Neighbour bits of a blob tile id, clockwise from north */
enum BlobBit : int {
    BLOB_N = 1,
    BLOB_NE = 2,
    BLOB_E = 4,
    BLOB_SE = 8,
    BLOB_S = 16,
    BLOB_SW = 32,
    BLOB_W = 64,
    BLOB_NW = 128,
};

/** Id of the plain bottom-texture tile in a blob tile set */
constexpr int BLOB_EMPTY = 256;

/** Clears the diagonal neighbours that do not count (those without both cells beside them) */
int reduceBlobMask(int neighbours);

/** The 47 blob tile ids, in the order of GameMaker's 47-tile auto tile template */
const std::vector<int>& blobTiles();

/**
 * The 16 path tile ids, by the sides they join: tile s (N = 1, E = 2, S = 4, W = 8) is the blob
 * id with those side neighbours
 */
const std::vector<int>& pathTiles();


/** A sheet cell that holds no tile */
constexpr int NO_TILE = -1;

/** Layer number of the weight mask in composeSheet and TileSet::layerImage */
constexpr int MASK_LAYER = -1;

/** Layer number of the generated normal map (see TileSet::normalImage) */
constexpr int NORMAL_LAYER = -2;


/** Offset between the ids of the layers of a layered blob tile set */
constexpr int BLOB_LAYER_STRIDE = 512;


/**
 * An extra set of texture maps (normal, height, roughness...) blended like the colour textures:
 * one image per terrain, lowest first
 */
struct MapLayer {
    std::string name;
    MapKind kind = MapKind::Data;
    std::vector<Image> images;
};


/**
 * Everything a tile set is made from. All images must be the same size.
 */
struct TileSetInputs {
    /**
     * Colour textures, lowest terrain first (for two terrains: bottom, then top). All must have
     * the same channel count and depth. An empty image stands for a transparent terrain.
     */
    std::vector<Image> terrains;
    std::vector<MapLayer> maps;     ///< extra layers; each has its own channel count and depth
    /** Height maps per terrain for height blending; missing or empty = the texture's brightness */
    std::vector<HeightMap> heights;
};


struct TileSetOptions {
    GradientParams params;   ///< validated; width and height must match the textures
    uint64_t seed = 0;
    TileKind kind = TileKind::Corner;
    int variants = 1;        ///< independently generated versions of every tile
    /**
     * Corner tiles: number of points at which seams may cross each edge. With more than one,
     * every combination gets its own tile, and maps can vary their coastlines.
     */
    int crossings = 1;
    /** Distance of the outermost crossing points from `seam` */
    double crossingSpread = 0.1;
    int frames = 1;          ///< animation frames; seams move through a loop
    /** How far all crossings move to and fro over the animation, like a tide */
    double tide = 0.0;
    /**
     * Per terrain: how far its texture moves over the animation, in texture widths and heights
     * (whole numbers loop seamlessly)
     */
    std::vector<std::array<double, 2>> flow;
    ColorSpace colorSpace = ColorSpace::Linear;
    WeightOptions weights;   ///< height blending and dithering
    /**
     * Bands, shades and cliff walls along the seams (colour only, not the other maps). Sets the
     * gradient's reach and cliff to fit them.
     */
    Decoration decoration;
    /**
     * Corner tiles: how strongly seams follow the low parts (cracks, gaps) of the textures on
     * both sides, from 0 (random) to 1, so stones and tufts are left whole. Uses the height maps.
     */
    double follow = 0.0;
    /**
     * Patches of a neighbouring terrain in every variant but the first of the plain tiles (dirt
     * in grass, grass in dirt), so plain ground repeats less. Not in the plain lowest terrain of
     * layered blob and path sets.
     */
    int patches = 0;
    double patchSize = 0.3; ///< largest patch diameter, in tile lengths
    /**
     * Corner tiles: seeds for single tiles by id, in place of `seed`, to reroll a tile or to keep
     * it while the rest change. Crossings do not depend on seeds, so the tiles still join.
     */
    std::map<int, uint64_t> tileSeeds;
    /**
     * Isometric tiles: every finished tile (square) is projected onto a 2:1 diamond, isoWidth
     * wide (see isometricImage); 0 = the tile width rounded down to a multiple of 4
     */
    bool isometric = false;
    int isoWidth = 0;
    /** Strength of the normal maps that NORMAL_LAYER makes (see TileSet::normalImage) */
    double normalStrength = 1.0;
};


/**
 * The corners and edges of a corner tile: the terrain at each corner (top-left, top-right,
 * bottom-left, bottom-right) and the crossing chosen on each edge (top, right, bottom, left;
 * always 0 on edges whose two corners are the same terrain)
 */
struct CornerTile {
    int corners[4] = {0, 0, 0, 0};
    int edges[4] = {0, 0, 0, 0};
};


/**
 * A generated tile set: for every variant and frame, the weights and images of every tile
 *
 * Corner tile sets with two terrains and one crossing per edge have the 16 corner masks as ids.
 * In general a corner tile's id is its corner index (the corners' terrains as digits of base
 * `terrains`, top-left lowest) plus terrains^4 times its edge code (the edges' crossings as
 * digits of base `crossings`, top edge lowest); see cornerTile and cornerId.
 *
 * Blob tile sets with two terrains have the blob neighbour masks as ids, and BLOB_EMPTY for the
 * plain bottom texture. With more terrains they are layered: terrain t (from 1) is drawn over
 * transparency, with ids (t - 1) * BLOB_LAYER_STRIDE + mask, to be stacked in layers over the
 * plain lowest terrain, BLOB_EMPTY.
 */
class TileSet {
public:
    TileKind kind = TileKind::Corner;
    int terrains = 2;
    int crossings = 1;
    bool layered = false;    ///< blob tiles of each terrain over transparency
    int variants = 1;
    int frames = 1;
    int tileWidth = 0;       ///< of the tile images (isometric: the diamonds)
    int tileHeight = 0;
    bool isometric = false;  ///< tiles are diamonds (their weights stay square)
    int squareSize = 0;      ///< isometric: the size of the square tiles they were made from
    int channels = 0;
    int depth = 8;
    /** The tile ids in every variant */
    std::vector<int> ids;
    /** Names of the extra map layers; layer i + 1 is maps[i] */
    std::vector<std::string> mapNames;

    bool has(int id) const { return id >= 0 && id < (int)slot_.size() && slot_[id] >= 0; }

    /** The tile's colour image */
    const Image& image(int id, int variant = 0, int frame = 0) const { return layers_[0][index(id, variant, frame)]; }

    double normalStrength = 1.0; ///< of normalImage

    /**
     * A layer image: 0 = colour, 1.. = extra maps, MASK_LAYER = the blend weights,
     * NORMAL_LAYER = the normal map
     */
    Image layerImage(int id, int variant, int layer, int frame = 0) const;

    /**
     * A normal map for 2D lighting (RGBA, Y up as Godot wants it): higher terrains stand above
     * lower ones, rising across the blend, and brighter texture pixels stand a little above
     * darker ones. The alpha is the colour image's.
     */
    Image normalImage(int id, int variant, int frame = 0) const;

    /** Number of layers: colour plus extra maps */
    int layerCount() const { return (int)layers_.size(); }

    /**
     * Weight of the texture below per pixel, for the seam of terrain `terrain` (from 1) over the
     * ones below it: 0 = that terrain, 1 = below. Layered blob tiles have a single seam, 1.
     */
    const Gradient& weights(int id, int variant = 0, int frame = 0, int terrain = 1) const;

    /** Corner tiles: the corners and edges of a tile id */
    CornerTile cornerTile(int id) const;

    /** Corner tiles: the id of a tile, or NO_TILE if the set has no such tile */
    int cornerId(const CornerTile& tile) const;

    /** Layered blob tiles: the terrain (from 1) of a tile, or 0 for the plain lowest terrain */
    int blobTerrain(int id) const { return id == BLOB_EMPTY ? 0 : id / BLOB_LAYER_STRIDE + 1; }

private:
    friend TileSet generateTileSet(const TileSetInputs&, const TileSetOptions&);
    size_t index(int id, int variant, int frame) const;

    std::vector<int> slot_; ///< position of each id in ids, or -1
    /** Per tile: one gradient per seam layer */
    std::vector<std::vector<Gradient>> weights_;
    std::vector<std::vector<Image>> layers_;
};


/**
 * Gradient settings for the quarter tiles that blob tiles are built from: half the tile size,
 * with lengths converted so that blend, roughness and scale stay the same in pixels. The seam
 * crosses quarter tile edges at `seam` of the quarter tile. Validate the result before use.
 */
GradientParams quarterParams(const GradientParams& params);


/**
 * Generates every tile of a tile set in parallel. The result depends only on the inputs, the
 * options and the seed.
 *
 * @throws std::invalid_argument if the textures and options do not fit together
 */
TileSet generateTileSet(const TileSetInputs& inputs, const TileSetOptions& options);

/** Generates a tile set from a top and a bottom texture */
TileSet generateTileSet(const Image& top, const Image& bottom, const TileSetOptions& options);


/**
 * Creates the random generator for one tile of one variant, so results depend only on the seed,
 * the tile and the variant, not on thread scheduling or the standard library
 */
std::mt19937_64 tileVariantRng(uint64_t seed, int id, int variant);


/**
 * Sheet arrangements
 */
enum class Layout {
    /**
     * All 16 corner tiles in a 4x4 grid. The tile with corner mask m is at column m % 4, row
     * m / 4. This is the complete set for corner-based ("dual grid") autotiling.
     *
     * With n terrains, the n^4 tiles fill an n^2 x n^2 grid by corner index. With several
     * crossings per edge, every tile follows in id order, n^2 * crossings per row.
     */
    Dual,

    /**
     * The original 5x3 sheet: an island of top texture (3x3), its inner corners (2x2), and the
     * bottom texture. The two diagonal tiles are not included.
     */
    Legacy,

    /**
     * The 47 blob tiles in GameMaker's template order, 8 per row, followed by the plain bottom
     * texture. Layered sets start with the plain lowest terrain, then each terrain's 47 tiles
     * from the next row on, 6 rows each.
     */
    Blob,

    /**
     * A GameMaker tile set for the 47-tile auto tile template: the first cell is left empty, as
     * GameMaker requires, and the 47 tiles follow in template order. Layered sets have the plain
     * lowest terrain in the second cell, and each terrain's 47 tiles from the next row on, 6 rows
     * each, for an auto tile per terrain.
     */
    GameMaker,

    /**
     * A GameMaker tile set for the 16-tile auto tile template: the first cell is left empty and
     * the 16 corner tiles follow in template order (the painted terrain is the top texture)
     */
    GameMaker16,

    /**
     * An RPG Maker MV, MZ, VX or VX Ace autotile (one A2 block of 2x3 tiles): the palette tile,
     * the inner corners, and a 2x2 island. RPG Maker builds every tile from their quarters.
     * Tiles are 48 px in MV and MZ, 32 px in VX and VX Ace.
     */
    RpgMaker,

    /**
     * An RPG Maker XP autotile (3x4 tiles of 32 px): the palette tile, an unused cell, the inner
     * corners, and a 3x3 island
     */
    RpgMakerXp,

    /**
     * Path tiles, 4 per row: the plain bottom texture first, then the 16 tiles from the next row
     * on, the tile joining sides s (N = 1, E = 2, S = 4, W = 8) at column s % 4, row 1 + s / 4.
     * Layered sets have a 4-row block per terrain.
     */
    Paths,
};


struct LayoutCell {
    int column = 0;
    int row = 0;
    int id = NO_TILE;
};


struct LayoutInfo {
    Layout layout;
    const char* name;        ///< as given on the command line
    TileKind kind;           ///< the kind of tile set the layout needs
    bool variants;           ///< whether several variants can be laid out (as blocks side by side)
    bool frames;             ///< whether several animation frames can be laid out (likewise)
    bool terrains;           ///< whether the layout can hold more than two terrains
    bool crossings;          ///< whether the layout can hold several crossings per edge
};


/** Every layout */
const std::vector<LayoutInfo>& layouts();

const LayoutInfo& layoutInfo(Layout layout);

/** "corner", "blob" or "path" */
const char* tileKindName(TileKind kind);

/** The layout with the given command-line name */
std::optional<Layout> findLayout(const std::string& name);


/** The tiles of one variant and frame of a tile set in a layout */
struct LayoutBlock {
    int columns = 0, rows = 0;
    std::vector<LayoutCell> cells;
};

/**
 * The block of tiles of a layout for a tile set
 *
 * @throws std::invalid_argument if the layout cannot hold the tile set
 */
LayoutBlock layoutBlock(const TileSet& set, Layout layout);


/**
 * One tile in a sheet. Each variant and frame has a block of tiles; block f * variants + v holds
 * variant v of frame f, that many block widths to the right of the first.
 */
struct SheetCell {
    int column = 0; ///< in the whole sheet
    int row = 0;
    int index = 0;  ///< (block) * (cells per block) + position of the cell in the layout
    int id = NO_TILE;
    int variant = 0;
    int frame = 0;
};


/**
 * The cells of a sheet with the given layout for a tile set
 *
 * @throws std::invalid_argument if the layout cannot hold the tile set
 */
std::vector<SheetCell> sheetCells(const TileSet& set, Layout layout);

/** Size of the sheet in tiles */
void sheetSize(const TileSet& set, Layout layout, int& columns, int& rows);


/**
 * Arranges the tiles in a sheet. Cells without a tile are left zero (transparent or black).
 *
 * @param layer 0 for the colour textures, 1.. for extra maps, MASK_LAYER for the weight mask
 * @param padding pixels around every tile, filled by repeating its edge pixels so that texture
 *        filtering and mipmaps do not bleed neighbouring tiles in: tile (c, r) is then at
 *        padding + c * (width + 2 * padding), likewise for rows
 */
Image composeSheet(const TileSet& set, Layout layout, int layer = 0, int padding = 0);


/** A tile placed in a map: its id and variant */
struct MapTile {
    int id = NO_TILE;
    int variant = 0;
};

/**
 * The tiles a map is drawn with (see renderMap), columns x rows of them, row by row, in layers:
 * one, or for layered blob and path sets the plain lowest terrain and then a layer per terrain
 * above it, NO_TILE where that terrain is absent
 */
struct MapTiles {
    int columns = 0, rows = 0;
    std::vector<std::vector<MapTile>> layers;
};

/**
 * The tiles renderMap draws a map with
 *
 * @throws std::invalid_argument if the rows are not all the same length or the grid is too small
 */
MapTiles mapTiles(const TileSet& set, const std::vector<std::string>& grid);


/**
 * Renders a map. Each row is a string with a character per map point or cell: '.' or ' ' for
 * the lowest terrain, a digit for that terrain, and any other character (such as 'X') for
 * terrain 1, the top texture of a two-terrain set. For a corner tile set the characters are map
 * points and each tile is drawn between four of them, so a grid of C x R points gives
 * (C - 1) x (R - 1) tiles; each edge's crossing is picked at random. For a blob tile set each
 * character is a cell, drawn with the tile that matches its neighbours (cells outside the grid
 * count as the lowest terrain); layered sets stack a layer per terrain. With several variants,
 * each tile is picked from a random variant.
 *
 * @param frame animation frame to draw
 *
 * @throws std::invalid_argument if the rows are not all the same length or the grid is too small
 */
Image renderMap(const TileSet& set, const std::vector<std::string>& grid, int frame = 0);


/** The map renderPreview draws, as rows for renderMap */
std::vector<std::string> previewGrid(const TileSet& set);

/**
 * Renders a small sample map (an island with a lake and diagonal connections) that uses every tile
 * of a two-terrain set, or a patchwork of every terrain
 */
Image renderPreview(const TileSet& set, int frame = 0);


/**
 * A well-mixed hash of a map position and a salt, for picking variants and crossings: the same
 * position always picks the same one
 */
uint32_t positionHash(int64_t column, int64_t row, uint32_t salt = 0);

} // namespace ct

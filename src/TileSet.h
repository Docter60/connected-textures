/**
 * @file TileSet.h
 *
 * Generates a set of connected tiles from two textures and arranges them in sheets
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Blend.h"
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


/** A sheet cell that holds no tile */
constexpr int NO_TILE = -1;

/** Layer number of the weight mask in composeSheet and TileSet::layerImage */
constexpr int MASK_LAYER = -1;


/** An extra pair of texture maps (normal, height, roughness...) blended like the colour textures */
struct MapPair {
    std::string name;
    MapKind kind = MapKind::Data;
    Image top, bottom;
};


/**
 * Everything a tile set is made from. All images must be the same size.
 */
struct TileSetInputs {
    Image top, bottom;          ///< colour textures, same channel count and depth
    std::vector<MapPair> maps;  ///< extra layers; each pair has its own channel count and depth
    HeightMap topHeight;        ///< used for height blending; empty = the top texture's brightness
    HeightMap bottomHeight;     ///< likewise for the bottom texture
};


struct TileSetOptions {
    GradientParams params;   ///< validated; width and height must match the textures
    uint64_t seed = 0;
    TileKind kind = TileKind::Corner;
    int variants = 1;        ///< independently generated versions of every tile
    ColorSpace colorSpace = ColorSpace::Linear;
    WeightOptions weights;   ///< height blending and dithering
};


/**
 * A generated tile set: for every variant, a weight map and an image per tile id
 */
class TileSet {
public:
    TileKind kind = TileKind::Corner;
    int variants = 1;
    int tileWidth = 0;
    int tileHeight = 0;
    int channels = 0;
    int depth = 8;
    /** The tile ids in every variant */
    std::vector<int> ids;
    /** Names of the extra map layers; layer i + 1 is maps[i] */
    std::vector<std::string> mapNames;

    bool has(int id) const { return id >= 0 && id < (int)slot_.size() && slot_[id] >= 0; }

    /** The tile's colour image */
    const Image& image(int id, int variant = 0) const { return layers_[0][index(id, variant)]; }

    /** The tile's image in a layer: 0 = colour, 1.. = extra maps */
    const Image& image(int id, int variant, int layer) const { return layers_.at(layer)[index(id, variant)]; }

    /** A layer image, or the weight mask for MASK_LAYER */
    Image layerImage(int id, int variant, int layer) const;

    /** Number of layers: colour plus extra maps */
    int layerCount() const { return (int)layers_.size(); }

    /** Weight of the bottom texture per pixel: 0 = top, 1 = bottom */
    const Gradient& weights(int id, int variant = 0) const { return weights_[index(id, variant)]; }

private:
    friend TileSet generateTileSet(const TileSetInputs&, const TileSetOptions&);
    size_t index(int id, int variant) const;

    std::vector<int> slot_; ///< position of each id in ids, or -1
    std::vector<Gradient> weights_;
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

/** Generates a tile set from colour textures alone */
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
     */
    Dual,

    /**
     * The original 5x3 sheet: an island of top texture (3x3), its inner corners (2x2), and the
     * bottom texture. The two diagonal tiles are not included.
     */
    Legacy,

    /**
     * The 47 blob tiles in GameMaker's template order, 8 per row, followed by the plain bottom
     * texture
     */
    Blob,

    /**
     * A GameMaker tile set for the 47-tile auto tile template: the first cell is left empty, as
     * GameMaker requires, and the 47 tiles follow in template order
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
    int columns, rows;       ///< size of one block of tiles
    bool variants;           ///< whether several variants can be laid out (as blocks side by side)
    std::vector<LayoutCell> cells;
};


/** Every layout */
const std::vector<LayoutInfo>& layouts();

const LayoutInfo& layoutInfo(Layout layout);

/** The layout with the given command-line name */
std::optional<Layout> findLayout(const std::string& name);


/**
 * One tile in a sheet. Variant v's block is v block widths to the right of variant 0's.
 */
struct SheetCell {
    int column = 0; ///< in the whole sheet
    int row = 0;
    int index = 0;  ///< v * (cells per block) + position of the cell in the layout
    int id = NO_TILE;
    int variant = 0;
};


/**
 * The cells of a sheet with the given layout for a tile set
 *
 * @throws std::invalid_argument if the layout needs a different kind of tile set, or the set has
 *         several variants and the layout cannot show them
 */
std::vector<SheetCell> sheetCells(const TileSet& set, Layout layout);


/**
 * Arranges the tiles in a sheet. Cells without a tile are left zero (transparent or black).
 *
 * @param layer 0 for the colour textures, 1.. for extra maps, MASK_LAYER for the weight mask
 */
Image composeSheet(const TileSet& set, Layout layout, int layer = 0);


/**
 * Renders a map. Each row is a string where 'X' (or any character other than '.' and ' ')
 * marks top texture. For a corner tile set the characters are map points and each tile is drawn
 * between four of them, so a grid of C x R points gives (C - 1) x (R - 1) tiles. For a blob tile
 * set each character is a cell, drawn with the tile that matches its neighbours (cells outside
 * the grid count as bottom texture). With several variants, each tile is picked from a random
 * variant.
 *
 * @throws std::invalid_argument if the rows are not all the same length or the grid is too small
 */
Image renderMap(const TileSet& set, const std::vector<std::string>& grid);


/**
 * Renders a small sample map (an island with a lake and diagonal connections) that uses every tile
 */
Image renderPreview(const TileSet& set);

} // namespace ct

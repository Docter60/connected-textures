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
};


/** A sheet cell that holds no tile */
constexpr int NO_TILE = -1;


struct TileSetOptions {
    GradientParams params;   ///< validated; width and height must match the textures
    uint64_t seed = 0;
    TileKind kind = TileKind::Corner;
    int variants = 1;        ///< independently generated versions of every tile
    ColorSpace colorSpace = ColorSpace::Linear;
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

    bool has(int id) const { return id >= 0 && id < (int)slot_.size() && slot_[id] >= 0; }

    /** The tile's image; layer 0 is the colour texture */
    const Image& image(int id, int variant = 0) const { return images_[index(id, variant)]; }

    /** Weight of the bottom texture per pixel: 0 = top, 1 = bottom */
    const Gradient& weights(int id, int variant = 0) const { return weights_[index(id, variant)]; }

private:
    friend TileSet generateTileSet(const Image&, const Image&, const TileSetOptions&);
    size_t index(int id, int variant) const;

    std::vector<int> slot_; ///< position of each id in ids, or -1
    std::vector<Gradient> weights_;
    std::vector<Image> images_;
};


/**
 * Generates every tile of a tile set in parallel. The result depends only on the inputs, the
 * options and the seed.
 *
 * @throws std::invalid_argument if the textures and options do not fit together
 */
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
 */
Image composeSheet(const TileSet& set, Layout layout);


/**
 * Renders a map. For a corner tile set, each row is a string of map points where 'X' (or any
 * character other than '.' and ' ') marks top texture, and each tile is drawn between four
 * points, so a grid of C x R points gives (C - 1) x (R - 1) tiles. With several variants, each
 * tile is picked from a random variant.
 *
 * @throws std::invalid_argument if the rows are not all the same length or the grid is too small
 */
Image renderMap(const TileSet& set, const std::vector<std::string>& grid);


/**
 * Renders a small sample map (an island with a lake and diagonal connections) that uses every tile
 */
Image renderPreview(const TileSet& set);

} // namespace ct

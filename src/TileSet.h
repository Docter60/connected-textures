/**
 * @file TileSet.h
 *
 * Generates every connected tile from two base textures and arranges them in a sheet
 */
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Image.h"
#include "TileGradient.h"

namespace ct {

/** One tile per corner mask, indexed by mask */
using TileArray = std::array<Image, TILE_COUNT>;


/** Colour space in which textures are mixed */
enum class ColorSpace {
    Linear, ///< convert sRGB to linear light first; transitions keep their brightness
    Srgb,   ///< mix the stored values directly, as the original program did
};


/**
 * Blends the top and bottom textures with a gradient. Pixels with weight 0 or 1 are copied
 * exactly. With an alpha channel, colours are mixed premultiplied so transparent pixels do not
 * bleed their colour into the result.
 *
 * @param top top texture
 * @param bottom bottom texture, same size and channel count as top
 * @param gradient weight of the bottom texture per pixel
 */
Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient, ColorSpace space = ColorSpace::Linear);


/**
 * Generates all 16 tiles in parallel. The result depends only on the inputs and seed.
 *
 * @param params validated gradient settings; width and height must match the textures
 */
TileArray generateTiles(const Image& top, const Image& bottom, const GradientParams& params, uint64_t seed,
                        ColorSpace space = ColorSpace::Linear);


/**
 * Sheet arrangements
 */
enum class Layout {
    /**
     * All 16 tiles in a 4x4 grid. The tile with corner mask m is at column m % 4, row m / 4,
     * where m adds CORNER_TL = 1, CORNER_TR = 2, CORNER_BL = 4 and CORNER_BR = 8 for each corner
     * that is top texture. This is the complete set for corner-based ("dual grid") autotiling.
     */
    Dual,

    /**
     * The original 5x3 sheet: an island of top texture (3x3), its inner corners (2x2), and the
     * bottom texture. One slot is left empty; the two diagonal tiles are not included.
     */
    Legacy,
};


/**
 * Arranges tiles in a sheet
 */
Image composeSheet(const TileArray& tiles, Layout layout);


/**
 * Renders a map from a grid of corner materials. Each row is a string where 'X' (or any
 * character other than '.' and ' ') marks a top-texture corner. A grid of C x R corners gives
 * (C - 1) x (R - 1) tiles, each picked by the four corners around it.
 *
 * @throws std::invalid_argument if the rows are not all the same length or the grid is smaller than 2x2
 */
Image renderMap(const TileArray& tiles, const std::vector<std::string>& corners);


/**
 * Renders a small sample map (an island with a lake and diagonal connections) that uses every tile
 */
Image renderPreview(const TileArray& tiles);

} // namespace ct

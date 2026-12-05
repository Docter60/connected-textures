/**
 * @file TileSet.h
 *
 * Generates every connected tile from two base textures and arranges them in a sheet
 */
#pragma once

#include <array>
#include <cstdint>

#include "Image.h"
#include "TileGradient.h"

namespace ct {

/** One tile per corner mask, indexed by mask */
using TileArray = std::array<Image, TILE_COUNT>;


/**
 * Blends the top and bottom textures with a gradient
 *
 * @param top top texture
 * @param bottom bottom texture, same size as top
 * @param gradient weight of the bottom texture per pixel
 */
Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient);


/**
 * Generates all 16 tiles in parallel. The result depends only on the inputs and seed.
 *
 * @param params validated gradient settings; width and height must match the textures
 */
TileArray generateTiles(const Image& top, const Image& bottom, const GradientParams& params, uint64_t seed);


/**
 * Sheet arrangements
 */
enum class Layout {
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

} // namespace ct

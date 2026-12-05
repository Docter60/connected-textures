/**
 * @file Blend.h
 *
 * Mixing two textures with a per-pixel weight
 */
#pragma once

#include "Image.h"
#include "TileGradient.h"

namespace ct {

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
 * @param bottom bottom texture, same size, channel count and depth as top
 * @param gradient weight of the bottom texture per pixel
 */
Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient, ColorSpace space = ColorSpace::Linear);

} // namespace ct

/**
 * @file Blend.h
 *
 * Mixing two textures with a per-pixel weight
 */
#pragma once

#include <vector>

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


/** How a pair of texture maps is mixed */
enum class MapKind {
    Color,  ///< colour: mixed in the chosen colour space, alpha premultiplied (as blendTile)
    Data,   ///< stored values mixed directly, every channel alike (height, roughness, masks...)
    Normal, ///< tangent-space normals in RGB: mixed as vectors and renormalised; alpha as data
};


/**
 * Blends two texture maps with a gradient, like blendTile but for any kind of map
 */
Image blendImages(const Image& top, const Image& bottom, const Gradient& gradient, MapKind kind,
                  ColorSpace space = ColorSpace::Linear);


/**
 * Blends a stack of textures: textures[0] at the bottom, then each textures[t] over the result
 * with weights[t - 1] (the weight of what is below). Like blendTile and blendImages, which it
 * uses for two textures; pixels that end up pure are copied exactly.
 *
 * @param textures at least two images of the same size, channel count and depth
 * @param weights one gradient fewer than textures
 */
Image blendStack(const std::vector<const Image*>& textures, const std::vector<const Gradient*>& weights, MapKind kind,
                 ColorSpace space = ColorSpace::Linear);


/** Per-pixel heights in [0, 1] */
struct HeightMap {
    int width = 0;
    int height = 0;
    std::vector<float> values;

    bool empty() const { return values.empty(); }
    float at(int x, int y) const { return values[(size_t)y * width + x]; }
};


/** Heights from an image: its brightness, ignoring alpha */
HeightMap heightMap(const Image& image);


/** How blending turns into texture in pixel-art style */
enum class Dither {
    None,    ///< mix colours smoothly
    Ordered, ///< each pixel is one texture or the other, in a regular 8x8 Bayer pattern
    Noise,   ///< each pixel is one texture or the other, at random
};


struct WeightOptions {
    /**
     * Height-based blending strength; 0 turns it off. In the transition, the texture that is
     * higher at a pixel wins, so stones and tufts poke through instead of fading out.
     */
    double height = 0.0;
    Dither dither = Dither::None;
};


/**
 * Applies height blending and dithering to a tile's weights. Pure pixels (weight 0 or 1) are not
 * changed, so tiles stay seamless.
 *
 * @param top heights of the top texture, or null
 * @param bottom heights of the bottom texture, or null
 */
void shapeWeights(Gradient& weights, const HeightMap* top, const HeightMap* bottom, const WeightOptions& options);


/**
 * The top texture's share of each pixel as a 16-bit grey image: white = top, black = bottom
 */
Image weightImage(const Gradient& weights);

/**
 * The shares of a stack of seams as a 16-bit image, a channel per seam (white = the terrain above
 * the seam); two seams give three channels, the last one black
 *
 * @throws std::invalid_argument for more than four seams
 */
Image weightImage(const std::vector<const Gradient*>& weights);

} // namespace ct

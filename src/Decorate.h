/**
 * @file Decorate.h
 *
 * Decorations drawn along the seams of finished tiles: a band of colour or texture (an outline,
 * foam, a rim of sand), a shade on the lower terrain beside the seam, and cliff walls below raised
 * terrain. They follow the seam distances of the tiles' gradients, which match across tile edges,
 * so decorated tiles stay seamless.
 */
#pragma once

#include <array>
#include <vector>

#include "Image.h"
#include "TileGradient.h"

namespace ct {

/**
 * How to decorate the seams. Lengths are fractions of the tile size; the band and shade must fit
 * within GradientParams::reach and cliffs need GradientParams::cliff (generateTileSet sets both).
 */
struct Decoration {
    /** Width of a band along every seam; 0 = none */
    double edgeWidth = 0.0;
    /** Where the band's middle lies: distance from the seam, positive towards the lower terrain */
    double edgeOffset = 0.0;
    /** Part of the band's half width over which it fades out: 0 = hard, 1 = soft throughout */
    double edgeSoftness = 0.5;
    /** Colour of the band: red, green, blue and opacity from 0 to 1, as stored in the image */
    std::array<double, 4> edgeColor{0.0, 0.0, 0.0, 1.0};
    /** Texture for the band instead of the colour (tile sized; tiled when smaller) */
    Image edgeTexture;

    /** Width of a shade cast on the lower terrain beside the seam; 0 = none */
    double shadeWidth = 0.0;
    /** How dark the shade is right at the seam, from 0 to 1 */
    double shade = 0.5;

    /** Height of a cliff wall below each raised terrain; 0 = none */
    double cliff = 0.0;
    /** How much darker the foot of the wall is than its top, from 0 to 1 */
    double cliffShade = 0.5;
    /** Texture of the walls; empty = each raised terrain's own texture, darkened */
    Image cliffTexture;

    bool any() const { return edgeWidth > 0.0 || shadeWidth > 0.0 || cliff > 0.0; }

    /** How far from the seam the band and the shade reach (for GradientParams::reach) */
    double reach() const;
};


/**
 * Decorates a finished tile
 *
 * @param tile the blended tile, changed in place
 * @param seams per seam, lowest first: its gradient, with signed distances
 * @param raised per seam: the texture of the terrain above it (for cliff walls), or nullptr
 * @throws std::invalid_argument if a seam has no distances
 */
void decorateTile(Image& tile, const std::vector<const Gradient*>& seams, const std::vector<const Image*>& raised,
                  const Decoration& decoration);

} // namespace ct

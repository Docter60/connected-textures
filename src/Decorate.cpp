/**
 * @file Decorate.cpp
 */
#include "Decorate.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ct {

double Decoration::reach() const {
    double r = 0.0;
    if (edgeWidth > 0.0)
        r = std::abs(edgeOffset) + edgeWidth / 2.0;
    if (shadeWidth > 0.0)
        r = std::max(r, shadeWidth);
    return r;
}


namespace {

/** A colour to draw: samples in 0..1 for every channel of the tile, and an opacity */
struct Paint {
    double color[3] = {0.0, 0.0, 0.0};
    double alpha = 1.0;
};


/** Draws paint over pixel (x, y) with coverage `cover`, keeping the tile's alpha straight */
void paintOver(Image& tile, int x, int y, const Paint& paint, double cover) {
    const double a = std::clamp(paint.alpha * cover, 0.0, 1.0);
    if (a <= 0.0)
        return;
    const double max = tile.maxValue();
    const int colors = tile.channels >= 3 ? 3 : 1;
    const bool hasAlpha = tile.channels == 2 || tile.channels == 4;
    const double below = hasAlpha ? tile.sample(x, y, colors) / max : 1.0;
    const double out = a + below * (1.0 - a);
    for (int c = 0; c < colors; ++c) {
        const double d = tile.sample(x, y, c) / max;
        const double v = out > 0.0 ? (paint.color[c] * a + d * below * (1.0 - a)) / out : 0.0;
        tile.setSample(x, y, c, (unsigned)std::lround(std::clamp(v, 0.0, 1.0) * max));
    }
    if (hasAlpha)
        tile.setSample(x, y, colors, (unsigned)std::lround(std::clamp(out, 0.0, 1.0) * max));
}


/** The paint of a texture's pixel (textures repeat when smaller than the tile) */
Paint texturePaint(const Image& texture, int x, int y, int colors) {
    const int tx = x % texture.width, ty = y % texture.height;
    const double max = texture.maxValue();
    Paint p;
    for (int c = 0; c < colors; ++c)
        p.color[c] = texture.sample(tx, ty, c) / max;
    if (texture.channels == 2 || texture.channels == 4)
        p.alpha = texture.sample(tx, ty, colors) / max;
    return p;
}


void checkTexture(const Image& texture, const Image& tile, const char* what) {
    if (!texture.empty() && (texture.channels != tile.channels || texture.depth != tile.depth))
        throw std::invalid_argument(std::string("decorateTile: the ") + what +
                                    " texture needs the tile's channel count and depth");
}


double smoothstep(double edge0, double edge1, double x) {
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace


void decorateTile(Image& tile, const std::vector<const Gradient*>& seams, const std::vector<const Image*>& raised,
                  const Decoration& decoration) {
    if (!decoration.any())
        return;
    checkTexture(decoration.edgeTexture, tile, "edge");
    checkTexture(decoration.cliffTexture, tile, "cliff");
    const int w = tile.width, h = tile.height;
    const int colors = tile.channels >= 3 ? 3 : 1;
    const double pixel = 1.0 / std::min(w, h);

    Paint edgeColor;
    if (colors == 3) {
        for (int c = 0; c < 3; ++c)
            edgeColor.color[c] = decoration.edgeColor[c];
    } else {
        edgeColor.color[0] = 0.2126 * decoration.edgeColor[0] + 0.7152 * decoration.edgeColor[1] +
                             0.0722 * decoration.edgeColor[2];
    }
    edgeColor.alpha = decoration.edgeColor[3];

    for (size_t s = 0; s < seams.size(); ++s) {
        const Gradient& seam = *seams[s];
        if (seam.width != w || seam.height != h || seam.distance.size() != (size_t)w * h)
            throw std::invalid_argument("decorateTile: every seam needs signed distances of the tile's size");
        auto distance = [&](int x, int y) { return (double)seam.distance[(size_t)y * w + x]; };

        // A shade on the lower terrain, darkest at the seam
        if (decoration.shadeWidth > 0.0 && decoration.shade > 0.0) {
            Paint black;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const double d = distance(x, y);
                    if (d > 0.0 && d < decoration.shadeWidth) {
                        const double f = 1.0 - d / decoration.shadeWidth;
                        paintOver(tile, x, y, black, decoration.shade * f * f);
                    }
                }
            }
        }

        // Cliff walls: below every pixel of raised terrain, the lower terrain is hidden by a wall.
        // Seams keep the wall height away from the bottom edge except where they cross it straight
        // down, so a column's wall never continues into the tile below, and above the top row a
        // column is as it is in the top row.
        if (decoration.cliff > 0.0) {
            const double height = decoration.cliff * h;
            const Image* wallTexture = !decoration.cliffTexture.empty() ? &decoration.cliffTexture
                                       : s < raised.size()                ? raised[s]
                                                                          : nullptr;
            const double darkest = std::clamp(decoration.cliffShade, 0.0, 1.0);
            for (int x = 0; x < w; ++x) {
                double lip = distance(x, 0) < 0.0 ? 0.0 : -std::numeric_limits<double>::infinity();
                for (int y = 0; y < h; ++y) {
                    if (distance(x, y) < 0.0) {
                        lip = y;
                        continue;
                    }
                    const double below = y - lip; // rows below the last raised pixel
                    const double cover = std::clamp(height - below + 1.0, 0.0, 1.0);
                    if (cover <= 0.0)
                        continue;
                    Paint wall = wallTexture ? texturePaint(*wallTexture, x, y, colors) : Paint{};
                    // Lit at the top, darker towards the foot
                    const double depth = std::clamp((below - 0.5) / height, 0.0, 1.0);
                    const double light = (1.0 - 0.35 * darkest) * (1.0 - darkest * depth);
                    for (int c = 0; c < colors; ++c)
                        wall.color[c] *= light;
                    paintOver(tile, x, y, wall, cover);
                }
            }
        }

        // A band along the seam
        if (decoration.edgeWidth > 0.0) {
            const double half = decoration.edgeWidth / 2.0;
            const double fade = std::max(half * std::clamp(decoration.edgeSoftness, 0.0, 1.0), pixel);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const double off = std::abs(distance(x, y) - decoration.edgeOffset);
                    if (off >= half)
                        continue;
                    const double cover = 1.0 - smoothstep(half - fade, half, off);
                    const Paint paint = decoration.edgeTexture.empty()
                                            ? edgeColor
                                            : texturePaint(decoration.edgeTexture, x, y, colors);
                    paintOver(tile, x, y, paint, cover);
                }
            }
        }
    }
}

} // namespace ct

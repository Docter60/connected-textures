/**
 * @file TileSet.cpp
 *
 * TileSet implementation file
 */
#include "TileSet.h"

#include "Parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace ct {

namespace {

double srgbToLinear(double v) {
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}


/**
 * Converts stored sample values to floats in [0, 1] and back, for one bit depth and colour space.
 * Decoding is a table lookup. Encoding to sRGB finds the stored value whose range contains v by
 * binary search over the range boundaries, which gives the same result as rounding the exact
 * sRGB curve without evaluating pow per sample.
 */
struct SampleCodec {
    int maxValue = 255;
    bool linear = false;
    std::vector<float> toFloat;    ///< by stored value
    std::vector<float> boundaries; ///< linear: value k encodes everything in [boundaries[k-1], boundaries[k])
    /** linear: the smallest stored value in each of BUCKETS equal slices of [0, 1] */
    std::vector<unsigned> bucketStart;
    static constexpr int BUCKETS = 1 << 16;

    SampleCodec(int depth, bool linear) : maxValue(depth == 16 ? 65535 : 255), linear(linear) {
        toFloat.resize((size_t)maxValue + 1);
        for (int i = 0; i <= maxValue; ++i)
            toFloat[i] = (float)(linear ? srgbToLinear((double)i / maxValue) : (double)i / maxValue);
        if (linear) {
            boundaries.resize((size_t)maxValue);
            for (int k = 0; k < maxValue; ++k)
                boundaries[k] = (float)srgbToLinear((k + 0.5) / maxValue);
            bucketStart.resize(BUCKETS);
            unsigned k = 0;
            for (int b = 0; b < BUCKETS; ++b) {
                float start = (float)b / BUCKETS;
                while (k < (unsigned)maxValue && boundaries[k] <= start)
                    ++k;
                bucketStart[b] = k;
            }
        }
    }

    unsigned encode(float v) const {
        v = std::clamp(v, 0.0f, 1.0f);
        if (!linear)
            return (unsigned)std::lround(v * (float)maxValue);
        // Start at the bucket's first value and step past the few boundaries inside the bucket
        unsigned k = bucketStart[std::min(BUCKETS - 1, (int)(v * BUCKETS))];
        while (k < (unsigned)maxValue && boundaries[k] <= v)
            ++k;
        return k;
    }

    static const SampleCodec& get(int depth, bool linear) {
        static const SampleCodec codecs[4] = {{8, false}, {8, true}, {16, false}, {16, true}};
        return codecs[(depth == 16 ? 2 : 0) + (linear ? 1 : 0)];
    }
};

} // namespace


Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient, ColorSpace space) {
    if (top.width != bottom.width || top.height != bottom.height || top.channels != bottom.channels ||
        top.depth != bottom.depth)
        throw std::invalid_argument("blendTile: textures must have the same size, channel count and depth");
    if (gradient.width != top.width || gradient.height != top.height)
        throw std::invalid_argument("blendTile: gradient size does not match the textures");

    const int channels = top.channels;
    const bool hasAlpha = channels == 2 || channels == 4;
    const int colorChannels = hasAlpha ? channels - 1 : channels;
    const SampleCodec& color = SampleCodec::get(top.depth, space == ColorSpace::Linear);
    const SampleCodec& plain = SampleCodec::get(top.depth, false);
    const size_t pixelBytes = top.bytesPerPixel();

    Image out(top.width, top.height, channels, top.depth);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const float r = gradient.at(x, y);
            if (r <= 0.0f || r >= 1.0f) {
                const unsigned char* src = r <= 0.0f ? top.at(x, y) : bottom.at(x, y);
                std::memcpy(out.at(x, y), src, pixelBytes);
                continue;
            }

            float ta = hasAlpha ? plain.toFloat[top.sample(x, y, channels - 1)] : 1.0f;
            float ba = hasAlpha ? plain.toFloat[bottom.sample(x, y, channels - 1)] : 1.0f;
            float alpha = (1.0f - r) * ta + r * ba;
            for (int c = 0; c < colorChannels; ++c) {
                float tc = color.toFloat[top.sample(x, y, c)], bc = color.toFloat[bottom.sample(x, y, c)];
                float mixed = alpha > 0.0f ? ((1.0f - r) * ta * tc + r * ba * bc) / alpha : (1.0f - r) * tc + r * bc;
                out.setSample(x, y, c, color.encode(mixed));
            }
            if (hasAlpha)
                out.setSample(x, y, channels - 1, plain.encode(alpha));
        }
    }
    return out;
}


TileArray generateTiles(const Image& top, const Image& bottom, const GradientParams& params, uint64_t seed,
                        ColorSpace space) {
    if (top.width != bottom.width || top.height != bottom.height)
        throw std::invalid_argument("Top and bottom images do not share the same dimensions");
    if (top.channels != bottom.channels || top.depth != bottom.depth)
        throw std::invalid_argument("Top and bottom images must have the same channel count and depth");
    if (params.width != top.width || params.height != top.height)
        throw std::invalid_argument("Gradient size does not match the images");

    TileArray tiles;
    parallelFor(TILE_COUNT, [&](int mask) {
        std::mt19937_64 rng = tileRng(seed, (unsigned)mask);
        tiles[mask] = blendTile(top, bottom, generateGradient((unsigned)mask, params, rng), space);
    });
    return tiles;
}


namespace {

struct Placement {
    int column, row;
    unsigned mask;
};

// Tile names refer to where the tile sits around an island of top texture.
constexpr Placement LEGACY_LAYOUT[] = {
    {0, 0, CORNER_BR},                         // NW outer corner
    {1, 0, CORNER_BL | CORNER_BR},             // N edge
    {2, 0, CORNER_BL},                         // NE outer corner
    {3, 0, 15u & ~CORNER_BR},                  // NW inner corner
    {4, 0, 15u & ~CORNER_BL},                  // NE inner corner
    {0, 1, CORNER_TR | CORNER_BR},             // W edge
    {1, 1, 15u},                               // top texture
    {2, 1, CORNER_TL | CORNER_BL},             // E edge
    {3, 1, 15u & ~CORNER_TR},                  // SW inner corner
    {4, 1, 15u & ~CORNER_TL},                  // SE inner corner
    {0, 2, CORNER_TR},                         // SW outer corner
    {1, 2, CORNER_TL | CORNER_TR},             // S edge
    {2, 2, CORNER_TL},                         // SE outer corner
    {3, 2, 0u},                                // bottom texture
};

} // namespace


Image composeSheet(const TileArray& tiles, Layout layout) {
    const int w = tiles[0].width, h = tiles[0].height;
    if (layout == Layout::Dual) {
        Image sheet(w * 4, h * 4, tiles[0].channels, tiles[0].depth);
        for (int mask = 0; mask < TILE_COUNT; ++mask)
            sheet.blit(tiles[mask], (mask % 4) * w, (mask / 4) * h);
        return sheet;
    }
    Image sheet(w * 5, h * 3, tiles[0].channels, tiles[0].depth);
    for (const Placement& p : LEGACY_LAYOUT)
        sheet.blit(tiles[p.mask], p.column * w, p.row * h);
    return sheet;
}


Image renderMap(const TileArray& tiles, const std::vector<std::string>& corners) {
    if (corners.size() < 2 || corners[0].size() < 2)
        throw std::invalid_argument("renderMap: the corner grid must be at least 2x2");
    for (const std::string& row : corners) {
        if (row.size() != corners[0].size())
            throw std::invalid_argument("renderMap: corner rows must all be the same length");
    }

    auto isTop = [&](size_t column, size_t row) {
        char c = corners[row][column];
        return c != '.' && c != ' ';
    };

    const int w = tiles[0].width, h = tiles[0].height;
    const size_t columns = corners[0].size() - 1, rows = corners.size() - 1;
    Image map(w * (int)columns, h * (int)rows, tiles[0].channels, tiles[0].depth);
    for (size_t row = 0; row < rows; ++row) {
        for (size_t column = 0; column < columns; ++column) {
            unsigned mask = (isTop(column, row) ? CORNER_TL : 0u) | (isTop(column + 1, row) ? CORNER_TR : 0u) |
                            (isTop(column, row + 1) ? CORNER_BL : 0u) | (isTop(column + 1, row + 1) ? CORNER_BR : 0u);
            map.blit(tiles[mask], (int)column * w, (int)row * h);
        }
    }
    return map;
}


Image renderPreview(const TileArray& tiles) {
    static const std::vector<std::string> corners = {
        ".............",
        "..XXXXX......",
        ".XXXXXXX..X..",
        ".XX...XX.X...",
        ".XX...XXX....",
        ".XXXXXXX..XX.",
        "..XXX.....XX.",
        "...X.........",
        ".............",
    };
    return renderMap(tiles, corners);
}

} // namespace ct

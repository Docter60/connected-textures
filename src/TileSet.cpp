/**
 * @file TileSet.cpp
 *
 * TileSet implementation file
 */
#include "TileSet.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace ct {

namespace {

struct SrgbTable {
    float toLinear[256];
    SrgbTable() {
        for (int i = 0; i < 256; ++i) {
            double v = i / 255.0;
            toLinear[i] = (float)(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
        }
    }
};

const SrgbTable& srgbTable() {
    static const SrgbTable table;
    return table;
}

float linearToSrgb(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

unsigned char toByte(float v) {
    return (unsigned char)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f);
}

} // namespace


Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient, ColorSpace space) {
    if (top.width != bottom.width || top.height != bottom.height || top.channels != bottom.channels)
        throw std::invalid_argument("blendTile: textures must have the same size and channel count");

    const int channels = top.channels;
    const bool hasAlpha = channels == 2 || channels == 4;
    const int colorChannels = hasAlpha ? channels - 1 : channels;
    const bool linear = space == ColorSpace::Linear;
    const SrgbTable& table = srgbTable();
    auto decode = [&](unsigned char v) { return linear ? table.toLinear[v] : v / 255.0f; };
    auto encode = [&](float v) { return toByte(linear ? linearToSrgb(v) : v); };

    Image out(top.width, top.height, channels);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const unsigned char* t = top.at(x, y);
            const unsigned char* b = bottom.at(x, y);
            unsigned char* o = out.at(x, y);
            const float r = gradient.at(x, y);
            if (r <= 0.0f || r >= 1.0f) {
                const unsigned char* src = r <= 0.0f ? t : b;
                std::copy(src, src + channels, o);
                continue;
            }

            float ta = hasAlpha ? t[channels - 1] / 255.0f : 1.0f;
            float ba = hasAlpha ? b[channels - 1] / 255.0f : 1.0f;
            float alpha = (1.0f - r) * ta + r * ba;
            for (int c = 0; c < colorChannels; ++c) {
                float tc = decode(t[c]), bc = decode(b[c]);
                float mixed = alpha > 0.0f ? ((1.0f - r) * ta * tc + r * ba * bc) / alpha : (1.0f - r) * tc + r * bc;
                o[c] = encode(mixed);
            }
            if (hasAlpha)
                o[channels - 1] = toByte(alpha);
        }
    }
    return out;
}


TileArray generateTiles(const Image& top, const Image& bottom, const GradientParams& params, uint64_t seed,
                        ColorSpace space) {
    if (top.width != bottom.width || top.height != bottom.height)
        throw std::invalid_argument("Top and bottom images do not share the same dimensions");
    if (top.channels != bottom.channels)
        throw std::invalid_argument("Top and bottom images must have the same channel count");
    if (params.width != top.width || params.height != top.height)
        throw std::invalid_argument("Gradient size does not match the images");

    TileArray tiles;
    std::atomic<int> next{0};
    std::exception_ptr failure;
    std::mutex failureMutex;

    auto worker = [&]() {
        for (int mask = next++; mask < TILE_COUNT; mask = next++) {
            try {
                std::mt19937_64 rng = tileRng(seed, (unsigned)mask);
                tiles[mask] = blendTile(top, bottom, generateGradient((unsigned)mask, params, rng), space);
            } catch (...) {
                std::lock_guard<std::mutex> lock(failureMutex);
                if (!failure)
                    failure = std::current_exception();
            }
        }
    };

    unsigned threadCount = std::clamp(std::thread::hardware_concurrency(), 1u, (unsigned)TILE_COUNT);
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < threadCount; ++i)
        threads.emplace_back(worker);
    worker();
    for (std::thread& t : threads)
        t.join();

    if (failure)
        std::rethrow_exception(failure);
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
        Image sheet(w * 4, h * 4, tiles[0].channels);
        for (int mask = 0; mask < TILE_COUNT; ++mask)
            sheet.blit(tiles[mask], (mask % 4) * w, (mask / 4) * h);
        return sheet;
    }
    Image sheet(w * 5, h * 3, tiles[0].channels);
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
    Image map(w * (int)columns, h * (int)rows, tiles[0].channels);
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

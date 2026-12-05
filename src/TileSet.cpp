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

Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient) {
    const int channels = std::min(top.channels, bottom.channels);
    Image out(top.width, top.height, channels);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const unsigned char* t = top.at(x, y);
            const unsigned char* b = bottom.at(x, y);
            unsigned char* o = out.at(x, y);
            float r = gradient.at(x, y);
            for (int c = 0; c < channels; ++c) {
                o[c] = (unsigned char)std::lround((1.0f - r) * t[c] + r * b[c]);
            }
        }
    }
    return out;
}


TileArray generateTiles(const Image& top, const Image& bottom, const GradientParams& params, uint64_t seed) {
    if (top.width != bottom.width || top.height != bottom.height)
        throw std::invalid_argument("Top and bottom images do not share the same dimensions");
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
                tiles[mask] = blendTile(top, bottom, generateGradient((unsigned)mask, params, rng));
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

} // namespace ct

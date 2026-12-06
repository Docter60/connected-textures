/**
 * @file tests.cpp
 *
 * Unit and property tests for the connected textures library. Run through CTest, or directly:
 * the program prints each failure and exits non-zero if any check failed.
 */
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Check.h"
#include "Cli.h"
#include "Export.h"
#include "Hex.h"
#include "Palette.h"
#include "Scripts.h"
#include "Image.h"
#include "Settings.h"
#include "TileGradient.h"
#include "TileSet.h"

namespace fs = std::filesystem;
using namespace ct;

namespace {

int failures = 0;
int checks = 0;

#define CHECK(condition)                                                                             \
    do {                                                                                             \
        ++checks;                                                                                    \
        if (!(condition)) {                                                                          \
            ++failures;                                                                              \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #condition << std::endl; \
        }                                                                                            \
    } while (0)

#define CHECK_MSG(condition, message)                                                                \
    do {                                                                                             \
        ++checks;                                                                                    \
        if (!(condition)) {                                                                          \
            ++failures;                                                                              \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #condition " -- "        \
                      << message << std::endl;                                                       \
        }                                                                                            \
    } while (0)

template <typename Exception, typename F>
bool throws(F&& f) {
    try {
        f();
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}


GradientParams makeParams(int width, int height) {
    GradientParams p;
    p.width = width;
    p.height = height;
    std::vector<std::string> warnings = validateParams(p);
    return p;
}


std::vector<Gradient> allGradients(const GradientParams& params, uint64_t seed) {
    std::vector<Gradient> gradients;
    for (unsigned mask = 0; mask < TILE_COUNT; ++mask) {
        std::mt19937_64 rng = tileRng(seed, mask);
        gradients.push_back(generateGradient(mask, params, rng));
    }
    return gradients;
}


bool bit(unsigned mask, unsigned corner) { return (mask & corner) != 0; }


/** Largest change between neighbouring pixels inside any tile, horizontally or vertically */
float largestInteriorStep(const std::vector<Gradient>& gradients) {
    float step = 0.0f;
    for (const Gradient& g : gradients) {
        for (int y = 0; y < g.height; ++y)
            for (int x = 1; x < g.width; ++x)
                step = std::max(step, std::abs(g.at(x, y) - g.at(x - 1, y)));
        for (int y = 1; y < g.height; ++y)
            for (int x = 0; x < g.width; ++x)
                step = std::max(step, std::abs(g.at(x, y) - g.at(x, y - 1)));
    }
    return step;
}


/**
 * For every pair of tiles that may be placed next to each other (their shared corners agree),
 * returns the largest change across the shared border.
 */
float largestBorderJump(const std::vector<Gradient>& gradients) {
    float jump = 0.0f;
    for (unsigned left = 0; left < TILE_COUNT; ++left) {
        for (unsigned right = 0; right < TILE_COUNT; ++right) {
            const Gradient& a = gradients[left];
            const Gradient& b = gradients[right];
            // Horizontal neighbours: left's right corners are right's left corners
            if (bit(left, CORNER_TR) == bit(right, CORNER_TL) && bit(left, CORNER_BR) == bit(right, CORNER_BL)) {
                for (int y = 0; y < a.height; ++y)
                    jump = std::max(jump, std::abs(a.at(a.width - 1, y) - b.at(0, y)));
            }
            // Vertical neighbours: upper tile is `left`, lower tile is `right`
            if (bit(left, CORNER_BL) == bit(right, CORNER_TL) && bit(left, CORNER_BR) == bit(right, CORNER_TR)) {
                for (int x = 0; x < a.width; ++x)
                    jump = std::max(jump, std::abs(a.at(x, a.height - 1) - b.at(x, 0)));
            }
        }
    }
    return jump;
}


Image solidImage(int width, int height, std::vector<unsigned char> color) {
    Image image(width, height, (int)color.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            std::copy(color.begin(), color.end(), image.at(x, y));
    return image;
}


Image noiseImage(int width, int height, int channels, unsigned seed) {
    Image image(width, height, channels);
    std::mt19937 rng(seed);
    for (unsigned char& v : image.pixels)
        v = (unsigned char)(rng() & 0xFF);
    return image;
}


Gradient constantGradient(int width, int height, float value) {
    Gradient g;
    g.width = width;
    g.height = height;
    g.weights.assign((size_t)width * height, value);
    return g;
}


TileSet makeSet(const Image& top, const Image& bottom, const GradientParams& params, uint64_t seed,
                ColorSpace space = ColorSpace::Linear, int variants = 1) {
    TileSetOptions options;
    options.params = params;
    options.seed = seed;
    options.colorSpace = space;
    options.variants = variants;
    return generateTileSet(top, bottom, options);
}


CliOptions parse(std::vector<std::string> args) {
    args.insert(args.begin(), "ct");
    std::vector<const char*> argv;
    for (const std::string& a : args)
        argv.push_back(a.c_str());
    return parseCommandLine((int)argv.size(), argv.data());
}


fs::path tempFile(const std::string& name) {
    return fs::temp_directory_path() / ("ct_tests_" + name);
}

// ---------------------------------------------------------------------------------------------

void testTilesAreSeamless() {
    struct Case {
        const char* name;
        std::function<void(GradientParams&)> adjust;
        int width, height;
    };
    const Case cases[] = {
        {"defaults 64", [](GradientParams&) {}, 64, 64},
        {"defaults 128", [](GradientParams&) {}, 128, 128},
        {"small 16", [](GradientParams&) {}, 16, 16},
        {"non-square 96x48", [](GradientParams&) {}, 96, 48},
        {"non-square 40x80", [](GradientParams&) {}, 40, 80},
        {"wave", [](GradientParams& p) { p.style = CurveStyle::Wave; p.waves = 7; }, 64, 64},
        {"rough", [](GradientParams& p) { p.roughness = 0.4; }, 64, 64},
        {"off-centre seam", [](GradientParams& p) { p.seam = 0.3; p.blend = 0.12; }, 64, 64},
        {"diagonals bottom", [](GradientParams& p) { p.diagonals = DiagonalConnect::Bottom; }, 64, 64},
        {"few samples", [](GradientParams& p) { p.samples = 5; }, 64, 64},
        {"fractal", [](GradientParams& p) { p.style = CurveStyle::Fractal; }, 64, 64},
        {"fractal coarse", [](GradientParams& p) { p.style = CurveStyle::Fractal; p.scale = 0.6; p.octaves = 2; }, 64, 64},
        {"smooth walk", [](GradientParams& p) { p.scale = 0.1; p.roughness = 0.2; }, 64, 64},
        {"hard edge", [](GradientParams& p) { p.blend = 0.0; }, 32, 32},
    };
    for (const Case& c : cases) {
        for (uint64_t seed : {1ull, 2ull, 12345678901234ull}) {
            GradientParams params;
            params.width = c.width;
            params.height = c.height;
            c.adjust(params);
            validateParams(params);
            std::vector<Gradient> gradients = allGradients(params, seed);
            float jump = largestBorderJump(gradients);
            float step = largestInteriorStep(gradients);
            // Neighbouring tiles must join no less smoothly than pixels inside a tile
            CHECK_MSG(jump <= step, c.name << " seed " << seed << ": border jump " << jump << " > interior step " << step);
        }
    }
}


/**
 * Tiles with seams that cross each edge at one of several points: every pair of tiles that
 * agree on their shared corners and crossing must join smoothly
 */
void testCrossingsAreSeamless() {
    struct Case {
        const char* name;
        std::function<void(GradientParams&)> adjust;
    };
    const Case cases[] = {
        {"crossings", [](GradientParams&) {}},
        {"crossings, rough wave", [](GradientParams& p) { p.style = CurveStyle::Wave; p.roughness = 0.3; }},
        {"crossings, cliff", [](GradientParams& p) { p.cliff = 0.1; p.blend = 0.05; p.signedDistance = true; }},
        {"crossings, animated", [](GradientParams& p) { p.phase = 0.3; }},
        {"crossings, decorations", [](GradientParams& p) { p.blend = 0.0; p.reach = 0.06; p.signedDistance = true; }},
    };
    const double choices[] = {0.4, 0.5, 0.6};
    for (const Case& c : cases) {
        GradientParams params;
        params.width = params.height = 40;
        params.spread = 0.1;
        c.adjust(params);
        validateParams(params);

        // Every tile: a mask and a choice for each edge (choices on uncrossed edges are ignored,
        // but generating them all keeps the bookkeeping simple)
        struct Tile {
            TileSpec spec;
            int choice[4];
            Gradient g;
        };
        std::vector<Tile> tiles;
        for (unsigned mask = 0; mask < TILE_COUNT; ++mask) {
            for (int code = 0; code < 81; ++code) {
                Tile t;
                t.spec.mask = mask;
                for (int e = 0, rest = code; e < 4; ++e, rest /= 3) {
                    t.choice[e] = rest % 3;
                    t.spec.crossings[e] = choices[t.choice[e]];
                }
                std::mt19937_64 rng = tileRng(code * 16 + mask, mask);
                t.g = generateGradient(t.spec, params, rng);
                tiles.push_back(std::move(t));
            }
        }
        float step = 0.0f, jump = 0.0f, distanceJump = 0.0f;
        for (const Tile& t : tiles) {
            step = std::max(step, largestInteriorStep({t.g}));
            CHECK_MSG(t.g.distance.size() == (params.signedDistance ? t.g.weights.size() : 0u), c.name);
        }
        for (const Tile& a : tiles) {
            for (const Tile& b : tiles) {
                const Gradient &ga = a.g, &gb = b.g;
                if (a.choice[EDGE_RIGHT] == b.choice[EDGE_LEFT] && bit(a.spec.mask, CORNER_TR) == bit(b.spec.mask, CORNER_TL) &&
                    bit(a.spec.mask, CORNER_BR) == bit(b.spec.mask, CORNER_BL)) {
                    for (int y = 0; y < ga.height; ++y) {
                        jump = std::max(jump, std::abs(ga.at(ga.width - 1, y) - gb.at(0, y)));
                        if (params.signedDistance)
                            distanceJump = std::max(distanceJump, std::abs(ga.distance[(size_t)y * ga.width + ga.width - 1] -
                                                                           gb.distance[(size_t)y * gb.width]));
                    }
                }
                if (a.choice[EDGE_BOTTOM] == b.choice[EDGE_TOP] && bit(a.spec.mask, CORNER_BL) == bit(b.spec.mask, CORNER_TL) &&
                    bit(a.spec.mask, CORNER_BR) == bit(b.spec.mask, CORNER_TR)) {
                    for (int x = 0; x < ga.width; ++x) {
                        jump = std::max(jump, std::abs(ga.at(x, ga.height - 1) - gb.at(x, 0)));
                        if (params.signedDistance)
                            distanceJump = std::max(distanceJump, std::abs(ga.distance[(size_t)(ga.height - 1) * ga.width + x] -
                                                                           gb.distance[x]));
                    }
                }
            }
        }
        CHECK_MSG(jump <= step, c.name << ": border jump " << jump << " > interior step " << step);

        // Tiles that share an edge's corners and crossing have (nearly) the same pixels along it
        float spread = 0.0f;
        for (int edge = 0; edge < 4; ++edge) {
            const unsigned ends[4][2] = {{CORNER_TL, CORNER_TR}, {CORNER_TR, CORNER_BR}, {CORNER_BL, CORNER_BR}, {CORNER_TL, CORNER_BL}};
            for (int corners = 0; corners < 4; ++corners) {
                for (int choice = 0; choice < 3; ++choice) {
                    const Gradient* first = nullptr;
                    for (const Tile& t : tiles) {
                        if (bit(t.spec.mask, ends[edge][0]) != bool(corners & 1) || bit(t.spec.mask, ends[edge][1]) != bool(corners & 2) ||
                            t.choice[edge] != choice)
                            continue;
                        if (!first) {
                            first = &t.g;
                            continue;
                        }
                        const Gradient& g = t.g;
                        int n = edge % 2 == 0 ? g.width : g.height;
                        for (int i = 0; i < n; ++i) {
                            int x = edge == EDGE_RIGHT ? g.width - 1 : edge == EDGE_LEFT ? 0 : i;
                            int y = edge == EDGE_BOTTOM ? g.height - 1 : edge == EDGE_TOP ? 0 : i;
                            spread = std::max(spread, std::abs(g.at(x, y) - first->at(x, y)));
                        }
                    }
                }
            }
        }
        // Seams meet edges at right angles; with cliffs they run straight out of them
        CHECK_MSG(spread <= (params.cliff > 0.0 ? 1e-6f : 0.01f), c.name << ": edge pixels differ by " << spread);
        // Across a border the distance changes by at most about a pixel's width
        CHECK_MSG(distanceJump <= 1.5f / params.width, c.name << ": distance jump " << distanceJump);
    }

    // Crossings too close to the corners are refused
    GradientParams params;
    params.width = params.height = 40;
    params.spread = 0.49;
    CHECK(throws<std::invalid_argument>([&] { validateParams(params); }));
    params.spread = 0.0;
    params.cliff = 0.3;
    CHECK(throws<std::invalid_argument>([&] { validateParams(params); }));
}


void testCornerPixelsArePure() {
    GradientParams params = makeParams(48, 48);
    std::vector<Gradient> gradients = allGradients(params, 7);
    for (unsigned mask = 0; mask < TILE_COUNT; ++mask) {
        const Gradient& g = gradients[mask];
        auto expect = [&](unsigned corner, int x, int y) {
            float want = bit(mask, corner) ? 0.0f : 1.0f;
            CHECK_MSG(g.at(x, y) == want, "mask " << mask << " corner " << corner << " = " << g.at(x, y));
        };
        expect(CORNER_TL, 0, 0);
        expect(CORNER_TR, g.width - 1, 0);
        expect(CORNER_BL, 0, g.height - 1);
        expect(CORNER_BR, g.width - 1, g.height - 1);
    }
}


void testSeamCrossesAtSeamDistance() {
    // Mask 3 (top two corners) is a horizontal seam at `seam` from the top
    GradientParams params = makeParams(100, 100);
    params.seam = 0.3;
    params.roughness = 0.0;
    std::mt19937_64 rng = tileRng(1, 3);
    Gradient g = generateGradient(CORNER_TL | CORNER_TR, params, rng);
    CHECK(g.at(50, 29) < 0.5f);
    CHECK(g.at(50, 30) > 0.5f);
    CHECK(g.at(50, 0) == 0.0f);
    CHECK(g.at(50, 99) == 1.0f);
}


void testDeterminism() {
    Image top = noiseImage(32, 32, 3, 1), bottom = noiseImage(32, 32, 3, 2);
    GradientParams params = makeParams(32, 32);
    TileSet a = makeSet(top, bottom, params, 99);
    TileSet b = makeSet(top, bottom, params, 99);
    TileSet c = makeSet(top, bottom, params, 100);
    bool same = true, differs = false;
    for (int m = 0; m < TILE_COUNT; ++m) {
        same = same && a.image(m).pixels == b.image(m).pixels;
        differs = differs || a.image(m).pixels != c.image(m).pixels;
    }
    CHECK(same);
    CHECK(differs);
}


void testGeneratedSizes() {
    for (auto [w, h] : {std::pair{17, 33}, std::pair{64, 16}, std::pair{2, 2}, std::pair{3, 5}}) {
        GradientParams params;
        params.width = w;
        params.height = h;
        params.seam = 0.5;
        params.blend = 0.01;
        // A 2-pixel tile cannot fit a seam between pure corners; it is rejected rather than mis-drawn
        if (std::min(w, h) <= 2) {
            CHECK(throws<std::invalid_argument>([&] { validateParams(params); }));
            continue;
        }
        validateParams(params);
        Image top = noiseImage(w, h, 4, 3), bottom = noiseImage(w, h, 4, 4);
        TileSet set = makeSet(top, bottom, params, 5);
        for (int id : set.ids)
            CHECK(set.image(id).width == w && set.image(id).height == h && set.image(id).channels == 4);
        Image dual = composeSheet(set, Layout::Dual);
        CHECK(dual.width == 4 * w && dual.height == 4 * h);
        Image legacy = composeSheet(set, Layout::Legacy);
        CHECK(legacy.width == 5 * w && legacy.height == 3 * h);
    }
}


void testVariants() {
    Image top = noiseImage(32, 32, 3, 1), bottom = noiseImage(32, 32, 3, 2);
    GradientParams params = makeParams(32, 32);
    TileSet one = makeSet(top, bottom, params, 7);
    TileSet three = makeSet(top, bottom, params, 7, ColorSpace::Linear, 3);
    bool firstMatches = true, othersDiffer = true;
    for (int m = 0; m < TILE_COUNT; ++m) {
        firstMatches = firstMatches && three.image(m, 0).pixels == one.image(m).pixels;
        if (m != 0 && m != 15) // the plain tiles are the same in every variant
            othersDiffer = othersDiffer && three.image(m, 1).pixels != three.image(m, 2).pixels;
    }
    CHECK(firstMatches);
    CHECK(othersDiffer);

    Image sheet = composeSheet(three, Layout::Dual);
    CHECK(sheet.width == 3 * 4 * 32 && sheet.height == 4 * 32);
    std::vector<SheetCell> cells = sheetCells(three, Layout::Dual);
    CHECK(cells.size() == 48);
    CHECK(cells[17].variant == 1 && cells[17].id == 1 && cells[17].column == 5 && cells[17].index == 17);
    CHECK(throws<std::invalid_argument>([&] { composeSheet(three, Layout::Legacy); }));
    CHECK(throws<std::out_of_range>([&] { three.image(3, 3); }));
}


/** Largest step across tile borders and inside tiles of a rendered map, in channel 0 */
std::pair<int, int> mapSteps(const Image& map, int size) {
    int interior = 0, border = 0;
    for (int y = 0; y < map.height; ++y) {
        for (int x = 1; x < map.width; ++x) {
            int d = std::abs(map.at(x, y)[0] - map.at(x - 1, y)[0]);
            (x % size == 0 ? border : interior) = std::max(x % size == 0 ? border : interior, d);
        }
    }
    for (int y = 1; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            int d = std::abs(map.at(x, y)[0] - map.at(x, y - 1)[0]);
            (y % size == 0 ? border : interior) = std::max(y % size == 0 ? border : interior, d);
        }
    }
    return {border, interior};
}


void testBlobTiles() {
    // The template order holds each of the 47 reduced neighbour masks once
    std::vector<int> tiles = blobTiles();
    CHECK(tiles.size() == 47);
    std::vector<int> sorted = tiles, reduced;
    std::sort(sorted.begin(), sorted.end());
    for (int m = 0; m < 256; ++m)
        reduced.push_back(reduceBlobMask(m));
    std::sort(reduced.begin(), reduced.end());
    reduced.erase(std::unique(reduced.begin(), reduced.end()), reduced.end());
    CHECK(sorted == reduced);
    CHECK(tiles[0] == 255 && tiles[46] == 0 && tiles[16] == reduceBlobMask(255 & ~BLOB_W));
    CHECK(reduceBlobMask(BLOB_NE | BLOB_N) == BLOB_N);

    const int size = 32;
    Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    for (Dither dither : {Dither::None, Dither::Noise}) {
        TileSetOptions options;
        options.params = makeParams(size, size);
        options.kind = TileKind::Blob;
        options.variants = 2;
        options.weights.dither = dither;
        options.colorSpace = ColorSpace::Srgb;
        TileSet set = generateTileSet(white, black, options);
        CHECK(set.ids.size() == 48 && set.image(BLOB_EMPTY).pixels == black.pixels);
        CHECK(set.image(255).pixels == white.pixels);

        // Any arrangement of cells joins seamlessly, including plain bottom cells
        std::mt19937 rng(11);
        std::vector<std::string> cells(14, std::string(18, '.'));
        for (std::string& row : cells)
            for (char& c : row)
                c = (rng() % 3) ? 'X' : '.';
        auto [border, interior] = mapSteps(renderMap(set, cells), size);
        CHECK_MSG(border <= interior, "blob border step " << border << " > interior step " << interior);

        // An isolated cell is top texture in the middle and bottom texture at its edges
        const Image& island = set.image(0);
        CHECK(island.at(size / 2, size / 2)[0] == 255);
        for (int i = 0; i < size; ++i)
            CHECK(island.at(i, 0)[0] == 0 && island.at(0, i)[0] == 0 && island.at(size - 1, i)[0] == 0 &&
                  island.at(i, size - 1)[0] == 0);
    }

    TileSetOptions odd;
    odd.params = makeParams(31, 32);
    odd.kind = TileKind::Blob;
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(solidImage(31, 32, {0}), solidImage(31, 32, {9}), odd); }));
}


/**
 * How RPG Maker MV builds each autotile shape from quarter tiles of an A2 block: for every shape,
 * the [column, row] of its top-left, top-right, bottom-left and bottom-right quarters in the
 * block's 4x6 grid of quarters. From Tilemap.FLOOR_AUTOTILE_TABLE in RPG Maker MV's core script
 * (MIT licence); VX, VX Ace and MZ use the same arrangement.
 */
const int RPG_MAKER_FLOOR[48][4][2] = {
    {{2,4},{1,4},{2,3},{1,3}},{{2,0},{1,4},{2,3},{1,3}},{{2,4},{3,0},{2,3},{1,3}},{{2,0},{3,0},{2,3},{1,3}},
    {{2,4},{1,4},{2,3},{3,1}},{{2,0},{1,4},{2,3},{3,1}},{{2,4},{3,0},{2,3},{3,1}},{{2,0},{3,0},{2,3},{3,1}},
    {{2,4},{1,4},{2,1},{1,3}},{{2,0},{1,4},{2,1},{1,3}},{{2,4},{3,0},{2,1},{1,3}},{{2,0},{3,0},{2,1},{1,3}},
    {{2,4},{1,4},{2,1},{3,1}},{{2,0},{1,4},{2,1},{3,1}},{{2,4},{3,0},{2,1},{3,1}},{{2,0},{3,0},{2,1},{3,1}},
    {{0,4},{1,4},{0,3},{1,3}},{{0,4},{3,0},{0,3},{1,3}},{{0,4},{1,4},{0,3},{3,1}},{{0,4},{3,0},{0,3},{3,1}},
    {{2,2},{1,2},{2,3},{1,3}},{{2,2},{1,2},{2,3},{3,1}},{{2,2},{1,2},{2,1},{1,3}},{{2,2},{1,2},{2,1},{3,1}},
    {{2,4},{3,4},{2,3},{3,3}},{{2,4},{3,4},{2,1},{3,3}},{{2,0},{3,4},{2,3},{3,3}},{{2,0},{3,4},{2,1},{3,3}},
    {{2,4},{1,4},{2,5},{1,5}},{{2,0},{1,4},{2,5},{1,5}},{{2,4},{3,0},{2,5},{1,5}},{{2,0},{3,0},{2,5},{1,5}},
    {{0,4},{3,4},{0,3},{3,3}},{{2,2},{1,2},{2,5},{1,5}},{{0,2},{1,2},{0,3},{1,3}},{{0,2},{1,2},{0,3},{3,1}},
    {{2,2},{3,2},{2,3},{3,3}},{{2,2},{3,2},{2,1},{3,3}},{{2,4},{3,4},{2,5},{3,5}},{{2,0},{3,4},{2,5},{3,5}},
    {{0,4},{1,4},{0,5},{1,5}},{{0,4},{3,0},{0,5},{1,5}},{{0,2},{3,2},{0,3},{3,3}},{{0,2},{1,2},{0,5},{1,5}},
    {{0,4},{3,4},{0,5},{3,5}},{{2,2},{3,2},{2,5},{3,5}},{{0,2},{3,2},{0,5},{3,5}},{{0,0},{1,0},{0,1},{1,1}},
};


void testRpgMakerLayouts() {
    const int size = 16, quarter = size / 2;
    Image top = noiseImage(size, size, 3, 5), bottom = noiseImage(size, size, 3, 6);
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.kind = TileKind::Blob;
    TileSet set = generateTileSet(top, bottom, options);

    // Every shape RPG Maker assembles from the block must be exactly one of the blob tiles, and
    // the 47 map shapes must give all 47 tiles
    Image block = composeSheet(set, Layout::RpgMaker);
    CHECK(block.width == 2 * size && block.height == 3 * size);
    std::vector<int> found;
    for (int shape = 0; shape < 47; ++shape) {
        Image assembled(size, size, 3);
        for (int q = 0; q < 4; ++q)
            assembled.blit(block, RPG_MAKER_FLOOR[shape][q][0] * quarter, RPG_MAKER_FLOOR[shape][q][1] * quarter,
                           quarter, quarter, (q % 2) * quarter, (q / 2) * quarter);
        int match = -1;
        for (int id : blobTiles())
            if (set.image(id).pixels == assembled.pixels)
                match = id;
        CHECK_MSG(match >= 0, "RPG Maker shape " << shape << " is not a blob tile");
        found.push_back(match);
    }
    std::sort(found.begin(), found.end());
    CHECK(std::unique(found.begin(), found.end()) == found.end());

    Image xp = composeSheet(set, Layout::RpgMakerXp);
    CHECK(xp.width == 3 * size && xp.height == 4 * size);
    std::vector<SheetCell> cells = sheetCells(set, Layout::RpgMakerXp);
    CHECK(cells.size() == 11);
    bool centreIsFill = false;
    for (const SheetCell& c : cells)
        centreIsFill = centreIsFill || (c.column == 1 && c.row == 2 && c.id == 255);
    CHECK(centreIsFill);
}


size_t countOf(const std::string& text, const std::string& part) {
    size_t count = 0;
    for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1))
        ++count;
    return count;
}


void testExports() {
    Image top = noiseImage(16, 16, 3, 1), bottom = noiseImage(16, 16, 3, 2);
    TileSetOptions options;
    options.params = makeParams(16, 16);
    options.variants = 2;
    TileSet corner = generateTileSet(top, bottom, options);
    ExportInfo info;
    info.name = "grass";
    info.terrainNames = {"dirt & stones", "grass"};
    info.image = "../sheets/grass.png";
    info.imageWidth = 128;
    info.imageHeight = 64;

    std::string tsx = tiledTileset(corner, Layout::Dual, info);
    CHECK(countOf(tsx, "<wangtile ") == 32);
    CHECK(tsx.find("type=\"corner\"") != std::string::npos);
    CHECK(tsx.find("columns=\"8\"") != std::string::npos && tsx.find("tilecount=\"32\"") != std::string::npos);
    CHECK(tsx.find("<wangtile tileid=\"1\" wangid=\"0,2,0,2,0,2,0,1\"/>") != std::string::npos); // mask 1: top-left
    CHECK(tsx.find("<wangtile tileid=\"4\" wangid=\"0,2,0,2,0,2,0,2\"/>") != std::string::npos); // variant 2, mask 0
    CHECK(tsx.find("dirt &amp; stones") != std::string::npos);
    CHECK(tsx.find("source=\"../sheets/grass.png\"") != std::string::npos);

    std::string tres = godotTileset(corner, Layout::Dual, info);
    CHECK(tres.find("terrain_set_0/mode = 1") != std::string::npos);
    CHECK(tres.find("path=\"../sheets/grass.png\"") != std::string::npos);
    CHECK(countOf(tres, "/terrain_set = 0") == 32);
    CHECK(tres.find("3:3/0/terrain = 0") != std::string::npos);                        // mask 15
    CHECK(tres.find("1:0/0/terrains_peering_bit/top_left_corner = 0") != std::string::npos);  // mask 1
    CHECK(tres.find("1:0/0/terrains_peering_bit/top_right_corner = 1") != std::string::npos);
    CHECK(throws<std::invalid_argument>([&] { gameMakerAutoTile(corner, Layout::Dual, info); }));
    CHECK(gml1Script(corner, Layout::Dual, "s").find("tile_add(") != std::string::npos);

    options.variants = 1;
    options.kind = TileKind::Blob;
    TileSet blob = generateTileSet(top, bottom, options);
    std::string blobTsx = tiledTileset(blob, Layout::Blob, info);
    CHECK(blobTsx.find("type=\"mixed\"") != std::string::npos);
    CHECK(countOf(blobTsx, "<wangtile ") == 46); // all but the isolated tile
    CHECK(blobTsx.find("<wangtile tileid=\"0\" wangid=\"1,1,1,1,1,1,1,1\"/>") != std::string::npos);
    std::string blobTres = godotTileset(blob, Layout::GameMaker, info);
    CHECK(blobTres.find("terrain_set_0/mode = 0") != std::string::npos);
    CHECK(countOf(blobTres, "/terrain_set = 0") == 47);
    CHECK(blobTres.find("0:0/0") == std::string::npos); // GameMaker's empty tile

    std::string gm = gameMakerAutoTile(blob, Layout::GameMaker, info);
    std::string list = "\"tiles\":[";
    for (int i = 1; i <= 47; ++i)
        list += std::to_string(i) + ",";
    CHECK(gm.find(list + "]") != std::string::npos);
    TileSet corner1 = generateTileSet(top, bottom, [&] { TileSetOptions o = options; o.kind = TileKind::Corner; return o; }());
    CHECK(gameMakerAutoTile(corner1, Layout::GameMaker16, info).find("\"tiles\":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,]") !=
          std::string::npos);

    // The script's lookup string sends every neighbour mask to the cell of the matching tile
    for (Layout layout : {Layout::Blob, Layout::GameMaker}) {
        std::string gml = gml1Script(blob, layout, "place_terrain");
        CHECK(gml.find("/// place_terrain(background, grid, x, y, depth)") != std::string::npos);
        size_t start = gml.find("lookup = \"") + 10;
        std::string lookup = gml.substr(start, gml.find('"', start) - start);
        CHECK(lookup.size() == 256);
        std::vector<SheetCell> cells = sheetCells(blob, layout);
        bool allMatch = lookup.size() == 256;
        for (int n = 0; n < 256 && allMatch; ++n) {
            int cell = lookup[n] - 40;
            int id = NO_TILE;
            for (const SheetCell& c : cells)
                if (c.row * 8 + c.column == cell)
                    id = c.id;
            allMatch = id == reduceBlobMask(n);
        }
        CHECK(allMatch);
        CHECK((gml.find("cell = 47;") != std::string::npos) == (layout == Layout::Blob)); // plain bottom cell
    }

    CHECK(relativeImagePath("out/maps/terrain.tsx", "out/sheets/terrain.png") == "../sheets/terrain.png");
    CHECK(relativeImagePath("terrain.tres", "terrain.png") == "terrain.png");
}


void testGameMakerLayouts() {
    Image top = noiseImage(16, 16, 4, 1), bottom = noiseImage(16, 16, 4, 2);
    TileSetOptions options;
    options.params = makeParams(16, 16);
    options.kind = TileKind::Blob;
    TileSet blob = generateTileSet(top, bottom, options);

    // The first cell is GameMaker's empty tile, then the 47 template slots
    Image sheet = composeSheet(blob, Layout::GameMaker);
    CHECK(sheet.width == 8 * 16 && sheet.height == 6 * 16);
    bool emptyFirst = true;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            emptyFirst = emptyFirst && sheet.at(x, y)[3] == 0;
    CHECK(emptyFirst);
    CHECK(std::memcmp(sheet.at(16, 0), blob.image(255).at(0, 0), 16 * 4) == 0); // slot 0: all filled
    std::vector<SheetCell> cells = sheetCells(blob, Layout::GameMaker);
    CHECK(cells.size() == 47 && cells[46].column == 7 && cells[46].row == 5 && cells[46].id == 0);
    CHECK(throws<std::invalid_argument>([&] { composeSheet(blob, Layout::Dual); }));

    options.kind = TileKind::Corner;
    TileSet corner = generateTileSet(top, bottom, options);
    std::vector<SheetCell> cells16 = sheetCells(corner, Layout::GameMaker16);
    CHECK(cells16.size() == 16 && cells16[0].column == 1 && cells16[0].id == 15 && cells16[15].id == 0);
}


void testBaseTilesAreExactCopies() {
    Image top = noiseImage(24, 24, 3, 10), bottom = noiseImage(24, 24, 3, 11);
    TileSet set = makeSet(top, bottom, makeParams(24, 24), 1);
    CHECK(set.image(15).pixels == top.pixels);
    CHECK(set.image(0).pixels == bottom.pixels);
}


void testValidateParams() {
    GradientParams p = makeParams(64, 64);
    p.seam = 0.25;
    p.blend = 0.5;
    std::vector<std::string> warnings = validateParams(p);
    CHECK(warnings.size() == 1);
    CHECK(p.blend < 0.25);

    for (double seam : {0.0, 1.0, -0.5, 2.0}) {
        GradientParams bad = makeParams(64, 64);
        bad.seam = seam;
        CHECK(throws<std::invalid_argument>([&] { validateParams(bad); }));
    }
    GradientParams bad = makeParams(64, 64);
    bad.blend = -0.01;
    CHECK(throws<std::invalid_argument>([&] { validateParams(bad); }));
    GradientParams hard = makeParams(64, 64);
    hard.blend = 0.0;
    CHECK(validateParams(hard).empty());
    bad = makeParams(64, 64);
    bad.samples = 2;
    CHECK(throws<std::invalid_argument>([&] { validateParams(bad); }));
    bad = makeParams(64, 64);
    bad.octaves = 0;
    CHECK(throws<std::invalid_argument>([&] { validateParams(bad); }));
    bad = makeParams(64, 64);
    bad.scale = -0.1;
    CHECK(throws<std::invalid_argument>([&] { validateParams(bad); }));
}


void testHardEdgesAndDithering() {
    GradientParams params = makeParams(32, 32);
    params.blend = 0.0;
    validateParams(params);
    bool binary = true;
    for (const Gradient& g : allGradients(params, 4))
        for (float w : g.weights)
            binary = binary && (w == 0.0f || w == 1.0f);
    CHECK(binary);

    // Dithering turns blends into whole pixels, keeping the average and the pure pixels
    GradientParams smooth = makeParams(64, 64);
    for (Dither dither : {Dither::Ordered, Dither::Noise}) {
        std::mt19937_64 rng = tileRng(5, CORNER_TL | CORNER_TR);
        Gradient g = generateGradient(CORNER_TL | CORNER_TR, smooth, rng);
        Gradient d = g;
        WeightOptions options;
        options.dither = dither;
        shapeWeights(d, nullptr, nullptr, options);
        double before = 0.0, after = 0.0;
        bool pureKept = true;
        binary = true;
        for (size_t i = 0; i < g.weights.size(); ++i) {
            before += g.weights[i];
            after += d.weights[i];
            binary = binary && (d.weights[i] == 0.0f || d.weights[i] == 1.0f);
            if (g.weights[i] == 0.0f || g.weights[i] == 1.0f)
                pureKept = pureKept && d.weights[i] == g.weights[i];
        }
        CHECK(binary);
        CHECK(pureKept);
        CHECK_MSG(std::abs(before - after) < 0.05 * before, "dither changes coverage: " << before << " -> " << after);
    }
}


void testHeightBlending() {
    GradientParams params = makeParams(48, 48);
    std::mt19937_64 rng = tileRng(2, CORNER_TL | CORNER_TR);
    Gradient g = generateGradient(CORNER_TL | CORNER_TR, params, rng);

    // A bottom texture that is higher everywhere pulls the transition towards the top texture
    HeightMap low{48, 48, std::vector<float>(48 * 48, 0.2f)}, high{48, 48, std::vector<float>(48 * 48, 0.8f)};
    Gradient shaped = g;
    WeightOptions options;
    options.height = 0.5;
    shapeWeights(shaped, &low, &high, options);
    double before = 0.0, after = 0.0;
    bool pureKept = true;
    for (size_t i = 0; i < g.weights.size(); ++i) {
        before += g.weights[i];
        after += shaped.weights[i];
        if (g.weights[i] == 0.0f || g.weights[i] == 1.0f)
            pureKept = pureKept && shaped.weights[i] == g.weights[i];
    }
    CHECK(pureKept);
    CHECK(after > before);

    HeightMap wrongSize{8, 8, std::vector<float>(64, 0.5f)};
    CHECK(throws<std::invalid_argument>([&] { shapeWeights(shaped, &wrongSize, &high, options); }));
}


void testMapsAndMask() {
    // Normal maps stay unit length; data maps mix plainly
    Image up = solidImage(2, 2, {128, 128, 255}), right = solidImage(2, 2, {255, 128, 128});
    Image normal = blendImages(up, right, constantGradient(2, 2, 0.5f), MapKind::Normal);
    double nx = normal.at(0, 0)[0] / 255.0 * 2 - 1, ny = normal.at(0, 0)[1] / 255.0 * 2 - 1,
           nz = normal.at(0, 0)[2] / 255.0 * 2 - 1;
    CHECK(std::abs(std::sqrt(nx * nx + ny * ny + nz * nz) - 1.0) < 0.02);
    CHECK(std::abs(nx - nz) < 0.02);
    Image data = blendImages(solidImage(2, 2, {0}), solidImage(2, 2, {200}), constantGradient(2, 2, 0.25f), MapKind::Data);
    CHECK(data.at(0, 0)[0] == 50);

    TileSetInputs inputs;
    inputs.terrains = {noiseImage(16, 16, 3, 2), noiseImage(16, 16, 3, 1)};
    inputs.maps.push_back({"normal", MapKind::Normal, {solidImage(16, 16, {255, 128, 128}), solidImage(16, 16, {128, 128, 255})}});
    inputs.maps.push_back({"height", MapKind::Data, {noiseImage(16, 16, 1, 4), noiseImage(16, 16, 1, 3)}});
    TileSetOptions options;
    options.params = makeParams(16, 16);
    TileSet set = generateTileSet(inputs, options);
    CHECK(set.layerCount() == 3 && set.mapNames.size() == 2 && set.mapNames[1] == "height");
    CHECK(set.layerImage(15, 0, 2).pixels == inputs.maps[1].images[1].pixels);
    Image heights = composeSheet(set, Layout::Dual, 2);
    CHECK(heights.channels == 1 && heights.width == 64);
    Image mask = composeSheet(set, Layout::Dual, MASK_LAYER);
    CHECK(mask.depth == 16 && mask.channels == 1);
    CHECK(mask.sample(16 * 3 + 8, 0, 0) == 65535 && mask.sample(8, 8, 0) == 0); // mask 3's top edge, mask 0

    inputs.maps[1].images[1] = noiseImage(8, 8, 1, 3);
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(inputs, options); }));
}


void testBlending() {
    Image red = solidImage(4, 4, {255, 0, 0}), green = solidImage(4, 4, {0, 255, 0});
    Image linear = blendTile(red, green, constantGradient(4, 4, 0.5f), ColorSpace::Linear);
    Image srgb = blendTile(red, green, constantGradient(4, 4, 0.5f), ColorSpace::Srgb);
    CHECK(srgb.at(0, 0)[0] == 128 && srgb.at(0, 0)[1] == 128);
    CHECK(linear.at(0, 0)[0] == 188 && linear.at(0, 0)[1] == 188);

    // A fully transparent texture must not tint the transition
    Image clearRed = solidImage(4, 4, {255, 0, 0, 0}), blue = solidImage(4, 4, {0, 0, 255, 255});
    Image mixed = blendTile(clearRed, blue, constantGradient(4, 4, 0.5f));
    const unsigned char* px = mixed.at(1, 1);
    CHECK(px[0] == 0 && px[1] == 0 && px[2] == 255);
    CHECK(px[3] == 128);

    // Weights 0 and 1 copy exactly
    Image a = noiseImage(4, 4, 2, 1), b = noiseImage(4, 4, 2, 2);
    CHECK(blendTile(a, b, constantGradient(4, 4, 0.0f)).pixels == a.pixels);
    CHECK(blendTile(a, b, constantGradient(4, 4, 1.0f)).pixels == b.pixels);

    CHECK(throws<std::invalid_argument>([&] { blendTile(red, blue, constantGradient(4, 4, 0.5f)); }));
}


/** A random map grid of terrain digits */
std::vector<std::string> randomGrid(int columns, int rows, int terrains, unsigned seed) {
    std::mt19937 rng(seed);
    std::vector<std::string> grid(rows, std::string(columns, '0'));
    for (std::string& row : grid)
        for (char& c : row)
            c = (char)('0' + rng() % terrains);
    return grid;
}


void testTerrainsAndCrossings() {
    const int size = 32;
    Image black = solidImage(size, size, {0}), grey = solidImage(size, size, {128}), white = solidImage(size, size, {255});

    // Tile counts and ids
    auto countFor = [&](int terrains, int crossings) {
        int count = 0;
        for (int index = 0; index < terrains * terrains * terrains * terrains; ++index) {
            int c[4] = {index % terrains, index / terrains % terrains, index / terrains / terrains % terrains,
                        index / terrains / terrains / terrains};
            int crossed = (c[0] != c[1]) + (c[1] != c[3]) + (c[2] != c[3]) + (c[0] != c[2]);
            count += (int)std::lround(std::pow(crossings, crossed));
        }
        return count;
    };
    CHECK(countFor(2, 1) == 16 && countFor(3, 1) == 81 && countFor(2, 3) == 272);

    TileSetInputs inputs;
    inputs.terrains = {black, grey, white};
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.params.spread = 0.08 + 0.03;
    validateParams(options.params);
    options.crossings = 2;
    options.crossingSpread = 0.08;
    options.variants = 2;
    options.frames = 3;
    options.tide = 0.03;
    options.seed = 11;
    TileSet set = generateTileSet(inputs, options);
    CHECK(set.terrains == 3 && set.crossings == 2 && (int)set.ids.size() == countFor(3, 2));
    bool roundTrip = true;
    for (int id : set.ids)
        roundTrip = roundTrip && set.cornerId(set.cornerTile(id)) == id;
    CHECK(roundTrip);
    CornerTile uncrossed; // all corners terrain 0, so no edge may pick a crossing
    uncrossed.edges[EDGE_TOP] = 1;
    CHECK(set.cornerId(uncrossed) == NO_TILE);

    // Maps join seamlessly in every frame, whatever crossings their edges pick
    const std::vector<std::string> grid = randomGrid(17, 13, 3, 5);
    for (int frame = 0; frame < 3; ++frame) {
        auto [border, interior] = mapSteps(renderMap(set, grid, frame), size);
        CHECK_MSG(border <= interior, "frame " << frame << ": border step " << border << " > interior step " << interior);
    }
    // Frames differ, variants differ, the plain tiles do not
    const int straight = set.cornerId({{2, 2, 0, 0}, {0, 0, 0, 0}});
    CHECK(set.image(straight, 0, 0).pixels != set.image(straight, 0, 1).pixels);
    CHECK(set.image(straight, 0, 0).pixels != set.image(straight, 1, 0).pixels);
    CHECK(set.image(0, 1, 2).pixels == black.pixels && set.image(set.cornerId({{1, 1, 1, 1}, {}}), 0, 1).pixels == grey.pixels);

    // Sheets hold every tile of every variant and frame
    int columns, rows;
    sheetSize(set, Layout::Dual, columns, rows);
    CHECK(columns == 9 * 2 * 2 * 3 && rows * 18 >= (int)set.ids.size());
    Image mask = composeSheet(set, Layout::Dual, MASK_LAYER);
    CHECK(mask.channels == 3 && mask.depth == 16);
    CHECK(throws<std::invalid_argument>([&] { layoutBlock(set, Layout::Legacy); }));
    CHECK(throws<std::invalid_argument>([&] { layoutBlock(set, Layout::GameMaker16); }));

    // Three terrains, one crossing: a 9x9 block by corner index
    options.crossings = 1;
    options.frames = 1;
    options.variants = 1;
    TileSet three = generateTileSet(inputs, options);
    CHECK(layoutBlock(three, Layout::Dual).columns == 9 && layoutBlock(three, Layout::Dual).rows == 9);

    // A transparent bottom terrain gets an alpha channel
    TileSetInputs clear;
    clear.terrains = {Image(), white};
    TileSet overlay = generateTileSet(clear, options);
    CHECK(overlay.channels == 2 && overlay.image(0).sample(5, 5, 1) == 0 && overlay.image(15).sample(5, 5, 1) == 255);

    // Layered blob sets: a block of 47 tiles per terrain over transparency, stacked in the map
    options.kind = TileKind::Blob;
    TileSet layered = generateTileSet(inputs, options);
    CHECK(layered.layered && layered.ids.size() == 47 * 2 + 1 && layered.channels == 2);
    CHECK(layered.blobTerrain(BLOB_LAYER_STRIDE + 255) == 2 && layered.blobTerrain(BLOB_EMPTY) == 0);
    CHECK(layered.image(BLOB_LAYER_STRIDE + 255).sample(3, 3, 0) == 255 && layered.image(0).sample(0, 0, 1) == 0);
    CHECK(layoutBlock(layered, Layout::GameMaker).rows == 13 && layoutBlock(layered, Layout::Blob).rows == 13);
    auto [border, interior] = mapSteps(renderMap(layered, randomGrid(12, 9, 3, 6)), size);
    CHECK_MSG(border <= interior, "layered: border step " << border << " > interior step " << interior);
    CHECK(throws<std::invalid_argument>([&] { layoutBlock(layered, Layout::RpgMaker); }));

    // Textures flow over the animation
    options.kind = TileKind::Corner;
    options.frames = 4;
    options.flow = {{0.0, 0.0}, {1.0, 0.0}};
    TileSetInputs moving;
    moving.terrains = {black, noiseImage(size, size, 1, 7)};
    TileSet flowing = generateTileSet(moving, options);
    const Image& first = flowing.image(15, 0, 0), &second = flowing.image(15, 0, 1);
    CHECK(second.sample(size / 4, 0, 0) == first.sample(0, 0, 0)); // a quarter tile per frame
}


void testPadding() {
    TileSetOptions options;
    options.params = makeParams(16, 16);
    TileSet set = generateTileSet(noiseImage(16, 16, 3, 1), noiseImage(16, 16, 3, 2), options);
    Image plain = composeSheet(set, Layout::Dual);
    Image padded = composeSheet(set, Layout::Dual, 0, 3);
    CHECK(padded.width == 4 * 22 && padded.height == 4 * 22);
    bool tilesMatch = true, edgesRepeat = true;
    for (int mask = 0; mask < 16; ++mask) {
        const int px = 3 + (mask % 4) * 22, py = 3 + (mask / 4) * 22, tx = (mask % 4) * 16, ty = (mask / 4) * 16;
        for (int y = -3; y < 19; ++y) {
            for (int x = -3; x < 19; ++x) {
                const unsigned char* got = padded.at(px + x, py + y);
                const unsigned char* want = plain.at(tx + std::clamp(x, 0, 15), ty + std::clamp(y, 0, 15));
                bool same = std::memcmp(got, want, 3) == 0;
                (x >= 0 && x < 16 && y >= 0 && y < 16 ? tilesMatch : edgesRepeat) &= same;
            }
        }
    }
    CHECK(tilesMatch && edgesRepeat);
    CHECK(throws<std::invalid_argument>([&] { composeSheet(set, Layout::Dual, 0, -1); }));

    ExportInfo info;
    info.padding = 3;
    CHECK(tiledTileset(set, Layout::Dual, info).find("spacing=\"6\" margin=\"3\"") != std::string::npos);
    std::string godot = godotTileset(set, Layout::Dual, info);
    CHECK(godot.find("margins = Vector2i(3, 3)") != std::string::npos && godot.find("separation = Vector2i(6, 6)") != std::string::npos);
    CHECK(sheetJson(set, Layout::Dual, info).find("\"x\": 25, \"y\": 3,") != std::string::npos); // tile 1
}


/** The GML scripts' pick function, in C++ */
int gmlPick(long long x, long long y, long long salt, long long seed, int count) {
    if (count <= 1)
        return 0;
    long long h = (x * 92821 + y * 68917 + (salt + seed * 4) * 51787 + 12345) % 2147483647;
    h = h * 48271 % 2147483647;
    h = h * 48271 % 2147483647;
    return (int)(h % count);
}


/** The numbers in the first "[...]" after `marker` in a script */
std::vector<int> scriptArray(const std::string& script, const std::string& marker) {
    size_t start = script.find('[', script.find(marker)) + 1, end = script.find(']', start);
    std::vector<int> values;
    std::istringstream in(script.substr(start, end - start));
    std::string item;
    while (std::getline(in, item, ','))
        values.push_back(std::stoi(item));
    return values;
}


/** Whether (), [] and {} pair up outside strings */
bool balanced(const std::string& code) {
    std::string stack;
    bool inString = false;
    for (char c : code) {
        if (c == '"')
            inString = !inString;
        if (inString)
            continue;
        if (c == '(' || c == '[' || c == '{')
            stack += c;
        else if (c == ')' || c == ']' || c == '}') {
            char open = c == ')' ? '(' : c == ']' ? '[' : '{';
            if (stack.empty() || stack.back() != open)
                return false;
            stack.pop_back();
        }
    }
    return stack.empty();
}


void testScripts() {
    const int size = 16;
    TileSetInputs inputs;
    inputs.terrains = {solidImage(size, size, {0}), solidImage(size, size, {128}), solidImage(size, size, {255})};
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.params.spread = 0.1;
    options.crossings = 2;
    options.variants = 2;
    TileSet set = generateTileSet(inputs, options);
    ExportInfo info;
    info.image = "terrain.png";
    info.terrainNames = {"water", "sand", "grass"};

    // The placement table finds every tile from its corners and crossings
    const CornerPlacement placement = cornerPlacement(set, Layout::Dual);
    const std::vector<SheetCell> cells = sheetCells(set, Layout::Dual);
    int columns, rows;
    sheetSize(set, Layout::Dual, columns, rows);
    bool tableFinds = true;
    for (int id : set.ids) {
        CornerTile tile = set.cornerTile(id);
        int tileIndex = placement.base[tile.corners[0] + 3 * (tile.corners[1] + 3 * (tile.corners[2] + 3 * tile.corners[3]))];
        for (int e = 0, digit = 1; e < 4; ++e) {
            const int ends[4][2] = {{0, 1}, {1, 3}, {2, 3}, {0, 2}};
            if (tile.corners[ends[e][0]] != tile.corners[ends[e][1]]) {
                tileIndex += tile.edges[e] * digit;
                digit *= 2;
            }
        }
        bool found = false;
        for (const SheetCell& cell : cells)
            found = found || (cell.id == id && cell.variant == 0 && cell.column == placement.columns[tileIndex] &&
                              cell.row == placement.rows[tileIndex]);
        tableFinds = tableFinds && found;
    }
    CHECK(tableFinds);

    // The GML function, run in C++ on a grid: every tile it draws must fit its corners and its
    // neighbours' crossings, and the tables in the script text must be the placement table
    const std::string gml = gmlScript(set, Layout::Dual, "terrain", info);
    CHECK(balanced(gml) && gml.find("function terrain_place(_tilemap, _grid, _seed = 0)") != std::string::npos);
    CHECK(scriptArray(gml, "static _base") == placement.base);
    CHECK(gml.find("(_x * 92821 + _y * 68917 + (_salt + _seed * 4) * 51787 + 12345) mod 2147483647") != std::string::npos);
    CHECK(gml.find("GameMaker keeps tile 0 of a tile set empty") != std::string::npos);
    CHECK(gml.find("terrain_pick(_i + 1, _j, 2, _seed, _crossings)") != std::string::npos);
    const std::vector<int> tileIndices = scriptArray(gml, "static _tiles");
    const std::vector<std::string> grid = randomGrid(9, 7, 3, 4);
    bool drawsRightTiles = true;
    for (int j = 0; j + 1 < 7; ++j) {
        for (int i = 0; i + 1 < 9; ++i) {
            int c[4] = {grid[j][i] - '0', grid[j][i + 1] - '0', grid[j + 1][i] - '0', grid[j + 1][i + 1] - '0'};
            int tile = placement.base[c[0] + 3 * (c[1] + 3 * (c[2] + 3 * c[3]))];
            CornerTile expected;
            std::copy(c, c + 4, expected.corners);
            const int keys[4][3] = {{i, j, 1}, {i + 1, j, 2}, {i, j + 1, 1}, {i, j, 2}};
            const int ends[4][2] = {{0, 1}, {1, 3}, {2, 3}, {0, 2}};
            for (int e = 0, digit = 1; e < 4; ++e) {
                if (c[ends[e][0]] != c[ends[e][1]]) {
                    int choice = gmlPick(keys[e][0], keys[e][1], keys[e][2], 0, 2);
                    expected.edges[e] = choice;
                    tile += choice * digit;
                    digit *= 2;
                }
            }
            const int variant = gmlPick(i, j, 3, 0, 2);
            const int index = tileIndices[tile] + variant * placement.blockColumns;
            const SheetCell* drawn = nullptr;
            for (const SheetCell& cell : cells)
                if (cell.row * columns + cell.column == index)
                    drawn = &cell;
            drawsRightTiles = drawsRightTiles && drawn && drawn->id == set.cornerId(expected) && drawn->variant == variant;
        }
    }
    CHECK(drawsRightTiles);

    // GameMaker 1: the same tables, packed into strings
    const std::string gml1 = gml1Script(set, Layout::Dual, "place_terrain", 2);
    CHECK(balanced(gml1) && gml1.find("tile_add(bg, 2 + (cell mod " + std::to_string(columns) + ") * 20") != std::string::npos);
    size_t start = gml1.find("base = \"") + 8;
    std::string base = gml1.substr(start, gml1.find('"', start) - start);
    bool decodes = base.size() == placement.base.size() * 3;
    for (size_t k = 0; decodes && k < placement.base.size(); ++k)
        decodes = (base[3 * k] - 48) * 1936 + (base[3 * k + 1] - 48) * 44 + base[3 * k + 2] - 49 == placement.base[k];
    CHECK(decodes);
    CHECK(base.find_first_of("\"\\") == std::string::npos);

    // Godot: a TileMapLayer script with the same tables, indented with tabs
    const std::string gd = godotScript(set, Layout::Dual, info);
    CHECK(balanced(gd) && gd.rfind("@tool\nextends TileMapLayer\n", 0) == 0);
    CHECK(scriptArray(gd, "const BASE") == placement.base);
    CHECK(gd.find("const PLAIN := [Vector2i(0, 0), Vector2i(4, 4), Vector2i(8, 8)]") == std::string::npos ||
          placement.columns.size() > 0);
    CHECK(gd.find("\n    ") == std::string::npos);
    CHECK(countOf(gd, "Vector2i(") >= set.ids.size());

    // Blob tiles: GameMaker 2 places layered sets one terrain at a time
    options.kind = TileKind::Blob;
    options.crossings = 1;
    options.variants = 1;
    options.params.spread = 0.0;
    TileSet layered = generateTileSet(inputs, options);
    const std::string blobGml = gmlScript(layered, Layout::GameMaker, "terrain", info);
    CHECK(balanced(blobGml) && blobGml.find("_terrain = 1, _seed = 0") != std::string::npos);
    const std::vector<int> lookup = scriptArray(blobGml, "static _lookup");
    CHECK(lookup.size() == 512 && lookup[255] == 8 && lookup[256 + 255] == 8 + 48); // first slot of each terrain
    CHECK(throws<std::invalid_argument>([&] { godotScript(layered, Layout::GameMaker, info); }));
    CHECK(throws<std::invalid_argument>([&] { gml1Script(layered, Layout::GameMaker, "s"); }));
}


void testPathTiles() {
    // The 16 path tiles: every combination of side neighbours, in side order N 1, E 2, S 4, W 8
    const std::vector<int>& paths = pathTiles();
    CHECK(paths.size() == 16 && paths[0] == 0 && paths[5] == (BLOB_N | BLOB_S) && paths[15] == (BLOB_N | BLOB_E | BLOB_S | BLOB_W));
    bool sidesOnly = true;
    for (int mask : paths)
        sidesOnly = sidesOnly && (mask & ~(BLOB_N | BLOB_E | BLOB_S | BLOB_W)) == 0 && reduceBlobMask(mask) == mask;
    CHECK(sidesOnly);

    const int size = 32;
    Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.kind = TileKind::Path;
    options.variants = 2;
    options.seed = 77;
    TileSet set = generateTileSet(white, black, options);
    CHECK(set.ids.size() == 17 && set.image(BLOB_EMPTY).pixels == black.pixels);

    // A path tile is the blob tile with the same neighbours
    options.kind = TileKind::Blob;
    TileSet blob = generateTileSet(white, black, options);
    bool sameAsBlob = true;
    for (int mask : paths)
        for (int variant = 0; variant < 2; ++variant)
            sameAsBlob = sameAsBlob && set.image(mask, variant).pixels == blob.image(mask, variant).pixels;
    CHECK(sameAsBlob);

    // A road from the north: top texture from the centre to the middle of the top edge only
    const Image& north = set.image(BLOB_N);
    CHECK(north.at(size / 2, 0)[0] == 255 && north.at(size / 2, size / 2)[0] == 255);
    CHECK(north.at(0, 0)[0] == 0 && north.at(size - 1, 0)[0] == 0 && north.at(size / 2, size - 1)[0] == 0 &&
          north.at(0, size / 2)[0] == 0 && north.at(size - 1, size / 2)[0] == 0);

    // Maps join side neighbours only, and every arrangement is seamless
    Image square = renderMap(set, {"XX", "XX"});
    Image topLeft(size, size, square.channels, square.depth);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            topLeft.at(x, y)[0] = square.at(x, y)[0];
    CHECK(topLeft.pixels == set.image(BLOB_E | BLOB_S, (int)(positionHash(0, 0) % 2)).pixels);
    std::mt19937 rng(5);
    std::vector<std::string> cells(14, std::string(18, '.'));
    for (std::string& row : cells)
        for (char& c : row)
            c = (rng() % 2) ? 'X' : '.';
    auto [border, interior] = mapSteps(renderMap(set, cells), size);
    CHECK_MSG(border <= interior, "path border step " << border << " > interior step " << interior);
    CHECK(renderPreview(set).width == 13 * size);

    // The paths layout: the plain tile, then tile s at column s % 4, row 1 + s / 4
    const LayoutBlock block = layoutBlock(set, Layout::Paths);
    CHECK(block.columns == 4 && block.rows == 5 && block.cells.size() == 17);
    CHECK(block.cells[0].id == BLOB_EMPTY && block.cells[0].column == 0 && block.cells[0].row == 0);
    CHECK(block.cells[1 + 6].id == (BLOB_E | BLOB_S) && block.cells[1 + 6].column == 2 && block.cells[1 + 6].row == 2);
    CHECK(throws<std::invalid_argument>([&] { layoutBlock(set, Layout::Blob); }));
    CHECK(throws<std::invalid_argument>([&] { layoutBlock(blob, Layout::Paths); }));

    // Engines: a Tiled edge set, Godot's "Match Sides", and GML that ignores diagonal neighbours
    ExportInfo info;
    info.image = "paths.png";
    const std::string tsx = tiledTileset(set, Layout::Paths, info);
    CHECK(tsx.find("type=\"edge\"") != std::string::npos && tsx.find("wangid=\"1,0,1,0,0,0,0,0\"") != std::string::npos);
    const std::string tres = godotTileset(set, Layout::Paths, info);
    CHECK(tres.find("terrain_set_0/mode = 2") != std::string::npos && tres.find("_corner") == std::string::npos);
    CHECK(tres.find("2:2/0/terrains_peering_bit/right_side = 0\n2:2/0/terrains_peering_bit/bottom_side = 0") !=
          std::string::npos);
    const std::vector<int> lookup = scriptArray(gmlScript(set, Layout::Paths, "road", info), "static _lookup");
    CHECK(lookup.size() == 256 && lookup[255] == lookup[85] && lookup[85] == 4 * 8 + 3 && lookup[2] == lookup[0] &&
          lookup[0] == 8); // the sheet is 8 tiles wide with two variants
    CHECK(sheetJson(set, Layout::Paths, info).find("\"kind\": \"path\"") != std::string::npos);
    CHECK(throws<std::invalid_argument>([&] { godotScript(set, Layout::Paths, info); }));
    options.kind = TileKind::Path;
    options.variants = 1;
    TileSet single = generateTileSet(white, black, options);
    CHECK(gml1Script(single, Layout::Paths, "place_road").find("tile_add(") != std::string::npos);

    // Several terrains: a block of 16 per terrain, over the plain lowest one
    TileSetInputs inputs;
    inputs.terrains = {black, solidImage(size, size, {128}), white};
    TileSet layered = generateTileSet(inputs, options);
    CHECK(layered.layered && layered.ids.size() == 33 && layoutBlock(layered, Layout::Paths).rows == 9);
    auto [layeredBorder, layeredInterior] = mapSteps(renderMap(layered, randomGrid(15, 11, 3, 8)), size);
    CHECK(layeredBorder <= layeredInterior);
}


/** Whether every wall ends inside its tile: in no column does raised terrain come within the wall
 * height of the bottom edge with lower terrain below it */
bool wallsEndInTile(const Gradient& seam, double cliff) {
    const int rows = (int)std::ceil(cliff * seam.height) + 1;
    for (int x = 0; x < seam.width; ++x) {
        if (seam.distance[(size_t)(seam.height - 1) * seam.width + x] < 0.0f)
            continue;
        for (int y = std::max(0, seam.height - 1 - rows); y < seam.height; ++y)
            if (seam.distance[(size_t)y * seam.width + x] < 0.0f)
                return false;
    }
    return true;
}


void testDecorations() {
    Decoration none;
    CHECK(!none.any() && none.reach() == 0.0);
    Decoration band;
    band.edgeWidth = 0.06;
    band.edgeOffset = -0.02;
    band.shadeWidth = 0.04;
    CHECK(band.any() && std::abs(band.reach() - 0.05) < 1e-12);

    const int size = 48;
    const Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.params.blend = 0.04;
    options.seed = 9;
    options.crossings = 2;
    options.variants = 2;
    TileSetInputs inputs;
    inputs.terrains = {black, white};
    const TileSet plain = generateTileSet(inputs, options);

    Decoration& d = options.decoration;
    d.edgeWidth = 0.04;
    d.edgeOffset = 0.03;
    d.edgeSoftness = 0.0;
    d.edgeColor = {0.5, 0.5, 0.5, 1.0};
    d.shadeWidth = 0.06;
    d.cliff = 0.12;
    const TileSet set = generateTileSet(inputs, options);

    // Plain tiles are left alone; tiles with seams get the band, which reaches the lower terrain
    CHECK(set.image(0).pixels == plain.image(0).pixels && set.image(15).pixels == plain.image(15).pixels);
    bool hasBand = false;
    for (int id : set.ids) {
        const Image& tile = set.image(id);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                hasBand = hasBand || (tile.at(x, y)[0] >= 120 && tile.at(x, y)[0] <= 135);
    }
    CHECK(hasBand);

    // Below a raised top half: the lit wall, then its darker foot, then the lower terrain
    CornerTile half;
    half.corners[0] = half.corners[1] = 1;
    const int halfId = set.cornerId(half);
    const Gradient& seam = set.weights(halfId, 0);
    int lip = 0;
    while (seam.distance[(size_t)(lip + 1) * size + size / 2] < 0.0f)
        ++lip;
    const Image& wall = set.image(halfId);
    const int top = wall.at(size / 2, lip + 2)[0], foot = wall.at(size / 2, lip + (int)(0.12 * size) - 1)[0];
    CHECK_MSG(top > foot && foot > 40 && top < 255, "wall " << top << " to " << foot);
    CHECK(wall.at(size / 2, lip + (int)(0.12 * size) + 3)[0] < 20 && wall.at(size / 2, lip - 4)[0] == 255);

    // Seamless: tiles that share an edge's corners and crossing have the same pixels along it,
    // and no wall reaches the bottom edge (so none would have to go on in the tile below)
    auto edgeSignature = [&](int id, int edge) {
        const CornerTile t = set.cornerTile(id);
        const int ends[4][2] = {{0, 1}, {1, 3}, {2, 3}, {0, 2}};
        return t.corners[ends[edge][0]] * 100 + t.corners[ends[edge][1]] * 10 + t.edges[edge];
    };
    bool sameEdges = true, wallsEnd = true;
    for (int edge = 0; edge < 4; ++edge) {
        for (int id : set.ids) {
            for (int other : set.ids) {
                if (edgeSignature(id, edge) != edgeSignature(other, edge))
                    continue;
                const Image &a = set.image(id, 1), &b = set.image(other, 0);
                for (int i = 0; i < size; ++i) {
                    const int x = edge == EDGE_RIGHT ? size - 1 : edge == EDGE_LEFT ? 0 : i;
                    const int y = edge == EDGE_BOTTOM ? size - 1 : edge == EDGE_TOP ? 0 : i;
                    sameEdges = sameEdges && a.at(x, y)[0] == b.at(x, y)[0];
                }
            }
        }
    }
    for (int id : set.ids)
        for (int variant = 0; variant < 2; ++variant)
            wallsEnd = wallsEnd && wallsEndInTile(set.weights(id, variant), 0.12);
    CHECK(sameEdges);
    CHECK(wallsEnd);

    // Blob, path and layered tiles get walls too, and the walls of a layer are opaque
    inputs.terrains = {black, solidImage(size, size, {128}), white};
    options.crossings = 1;
    options.variants = 1;
    d.cliff = 0.08; // blob tiles are built from quarter tiles, which need room for twice the height
    for (TileKind kind : {TileKind::Corner, TileKind::Blob, TileKind::Path}) {
        options.kind = kind;
        const TileSet many = generateTileSet(inputs, options);
        bool end = true;
        for (int id : many.ids)
            for (int t = 0; t < (many.layered && id != BLOB_EMPTY ? 1 : many.terrains - 1); ++t)
                end = end && (id == BLOB_EMPTY || wallsEndInTile(many.weights(id, 0, 0, t + 1), 0.08));
        CHECK_MSG(end, tileKindName(kind) << " walls reach the bottom edge");
        if (many.layered) {
            // Below the top terrain's lone cell, over transparency: an opaque, darkened wall
            const int lone = BLOB_LAYER_STRIDE; // second layer, no neighbours
            const Gradient& g = many.weights(lone);
            int lip = size / 2;
            while (g.distance[(size_t)(lip + 1) * size + size / 2] < 0.0f)
                ++lip;
            const Image& tile = many.image(lone);
            CHECK(tile.channels == 2 && tile.at(size / 2, lip + 2)[1] == 255 && tile.at(size / 2, lip + 2)[0] < 255 &&
                  tile.at(size / 2, lip + 2)[0] > 100);
            CHECK(tile.at(size / 2, size - 1)[1] == 0);
        }
    }

    // Decorations that reach farther than the tiles allow are refused
    options.kind = TileKind::Corner;
    d.edgeWidth = 1.2;
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(inputs, options); }));
}


void testGuidedSeams() {
    // A guide with a cheap valley across the tile: a seam between a top and a bottom half moves
    // into it, but still crosses the edges where it must
    const int size = 64;
    GradientParams params = makeParams(size, size);
    SeamGuide guide;
    guide.width = guide.height = size;
    guide.strength = 1.0;
    guide.cost.assign((size_t)size * size, 1.0f);
    const int valley = (int)(0.64 * size);
    for (int y = valley - 1; y <= valley + 1; ++y)
        for (int x = 0; x < size; ++x)
            guide.cost[(size_t)y * size + x] = 0.0f;
    auto seamRow = [&](const Gradient& g, int x) {
        int y = 0;
        while (y < size && g.at(x, y) < 0.5f)
            ++y;
        return y;
    };
    bool followed = true, crossed = true;
    for (uint64_t seed = 1; seed <= 5; ++seed) {
        std::mt19937_64 rng = tileRng(seed, 3);
        const Gradient g = generateGradient(uniformTile(CORNER_TL | CORNER_TR, 0.5), params, rng, &guide);
        followed = followed && std::abs(seamRow(g, size / 2) - valley) <= 2;
        crossed = crossed && std::abs(seamRow(g, 0) - size / 2) <= 1 && std::abs(seamRow(g, size - 1) - size / 2) <= 1;
    }
    CHECK(followed);
    CHECK(crossed);

    // Strength 0 leaves the random seam as it was
    guide.strength = 0.0;
    std::mt19937_64 a = tileRng(4, 3), b = tileRng(4, 3);
    CHECK(generateGradient(uniformTile(CORNER_TL, 0.5), params, a, &guide).weights ==
          generateGradient(uniformTile(CORNER_TL, 0.5), params, b).weights);

    // A tile set whose seams follow its textures still has the same pixels along shared edges
    Image stones(size, size, 1), sand = solidImage(size, size, {90});
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            stones.at(x, y)[0] = (unsigned char)(127 + 120 * std::sin(x * 0.4) * std::cos(y * 0.3));
    TileSetOptions options;
    options.params = params;
    options.follow = 0.8;
    options.crossings = 2;
    TileSet set = generateTileSet(stones, sand, options);
    options.follow = 0.0;
    TileSet random = generateTileSet(stones, sand, options);
    bool sameEdges = true, changed = false;
    for (int id : set.ids) {
        changed = changed || set.weights(id).weights != random.weights(id).weights;
        for (int other : set.ids) {
            const CornerTile a = set.cornerTile(id), b = set.cornerTile(other);
            // Right edges with the same corners and crossing
            if (a.corners[1] == b.corners[1] && a.corners[3] == b.corners[3] && a.edges[EDGE_RIGHT] == b.edges[EDGE_RIGHT])
                for (int y = 0; y < size; ++y)
                    sameEdges = sameEdges && std::abs(set.weights(id).at(size - 1, y) - set.weights(other).at(size - 1, y)) <= 0.01f;
        }
    }
    CHECK(changed);
    CHECK(sameEdges);
    options.follow = 0.5;
    options.kind = TileKind::Blob;
    options.crossings = 1;
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(stones, sand, options); }));
}


void testPatches() {
    const int size = 48;
    const Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    for (TileKind kind : {TileKind::Corner, TileKind::Blob}) {
        TileSetOptions options;
        options.params = makeParams(size, size);
        options.kind = kind;
        options.variants = 3;
        options.seed = 21;
        const TileSet without = generateTileSet(white, black, options);
        options.patches = 2;
        const TileSet with = generateTileSet(white, black, options);

        // Only the plain tiles' later variants change; their borders stay pure, so they still join
        const int plainTop = kind == TileKind::Corner ? 15 : 255, plainBottom = kind == TileKind::Corner ? 0 : BLOB_EMPTY;
        bool othersSame = true;
        for (int id : with.ids)
            for (int v = 0; v < 3; ++v)
                if ((id != plainTop && id != plainBottom) || v == 0)
                    othersSame = othersSame && with.image(id, v).pixels == without.image(id, v).pixels;
        CHECK_MSG(othersSame, tileKindName(kind));
        for (int id : {plainTop, plainBottom}) {
            const unsigned char outside = id == plainTop ? 255 : 0;
            for (int v = 1; v < 3; ++v) {
                const Image& tile = with.image(id, v);
                bool patched = false, pureBorder = true;
                for (int y = 0; y < size; ++y) {
                    for (int x = 0; x < size; ++x) {
                        patched = patched || tile.at(x, y)[0] != outside;
                        if (x < 2 || y < 2 || x >= size - 2 || y >= size - 2)
                            pureBorder = pureBorder && tile.at(x, y)[0] == outside;
                    }
                }
                CHECK_MSG(patched && pureBorder, tileKindName(kind) << " tile " << id << " variant " << v);
                // The weights show the patches too
                const Gradient& g = with.weights(id, v);
                CHECK(*std::max_element(g.weights.begin(), g.weights.end()) !=
                      *std::min_element(g.weights.begin(), g.weights.end()));
            }
        }
    }

    // Three terrains: patches of the terrain below, or above for the lowest
    TileSetInputs inputs;
    inputs.terrains = {black, solidImage(size, size, {128}), white};
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.variants = 2;
    options.patches = 3;
    const TileSet set = generateTileSet(inputs, options);
    auto values = [&](int terrain) {
        CornerTile tile;
        for (int& c : tile.corners)
            c = terrain;
        std::set<int> seen;
        const Image& image = set.image(set.cornerId(tile), 1);
        for (size_t i = 0; i < image.pixels.size(); ++i)
            seen.insert(image.pixels[i]);
        return seen;
    };
    CHECK(values(0).count(128) && !values(0).count(255));
    CHECK(values(1).count(0) && !values(1).count(255));
    CHECK(values(2).count(128) && !values(2).count(0));

    // Patches that cannot fit are refused
    options.patchSize = 0.9;
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(inputs, options); }));
}


void testTileSeeds() {
    const int size = 32;
    const Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.seed = 5;
    options.variants = 2;
    const TileSet base = generateTileSet(white, black, options);
    options.tileSeeds = {{6, 99}};
    const TileSet rerolled = generateTileSet(white, black, options);
    options.tileSeeds.clear();
    options.seed = 99;
    const TileSet other = generateTileSet(white, black, options);

    // Only the rerolled tile changes, into the tile that its seed gives
    bool othersKept = true;
    for (int id : base.ids)
        if (id != 6)
            othersKept = othersKept && rerolled.image(id, 1).pixels == base.image(id, 1).pixels;
    CHECK(othersKept);
    CHECK(rerolled.image(6, 1).pixels != base.image(6, 1).pixels && rerolled.image(6, 1).pixels == other.image(6, 1).pixels);

    options.tileSeeds = {{16, 1}};
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(white, black, options); }));
    options.tileSeeds = {{6, 1}};
    options.kind = TileKind::Blob;
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(white, black, options); }));

    CliOptions o = parse({"-t", "a.png", "-b", "b.png", "-o", "o.png", "--tile-seed", "6=42,9=7", "--tile-seed", "3=1"});
    CHECK(o.tileSeeds.size() == 3 && o.tileSeeds[6] == 42 && o.tileSeeds[9] == 7 && o.tileSeeds[3] == 1);
    for (const char* bad : {"6", "6=", "x=1", "6=-1", "6=1,"})
        CHECK_MSG(throws<UsageError>([&] { parse({"-t", "a.png", "-b", "b.png", "-o", "o.png", "--tile-seed", bad}); }), bad);
}


void testPalettes() {
    // Palette files of every kind
    const fs::path gpl = tempFile("p.gpl"), hex = tempFile("p.hex"), paintNet = tempFile("p.txt"), image = tempFile("p.png");
    {
        std::ofstream(gpl) << "GIMP Palette\nName: test\nColumns: 2\n# comment\n  0   0   0\tblack\n255 128 0 orange\n";
        std::ofstream(hex) << "000000\n#ff8000\n\n";
        std::ofstream(paintNet) << "; paint.net palette\nFF000000\n80FF8000\n";
    }
    Image swatches(3, 1, 4);
    const unsigned char colors[3][4] = {{0, 0, 0, 255}, {255, 128, 0, 255}, {0, 0, 0, 255}};
    for (int x = 0; x < 3; ++x)
        std::copy(colors[x], colors[x] + 4, swatches.at(x, 0));
    savePng(swatches, image);
    const std::array<uint8_t, 4> black{0, 0, 0, 255}, orange{255, 128, 0, 255};
    CHECK(loadPalette(gpl).colors == (std::vector<std::array<uint8_t, 4>>{black, orange}));
    CHECK(loadPalette(hex).colors == (std::vector<std::array<uint8_t, 4>>{black, orange}));
    CHECK(loadPalette(paintNet).colors == (std::vector<std::array<uint8_t, 4>>{black, {255, 128, 0, 128}}));
    CHECK(loadPalette(image).colors == (std::vector<std::array<uint8_t, 4>>{black, orange}));
    {
        std::ofstream(hex) << "00000\n";
    }
    CHECK(throws<std::runtime_error>([&] { loadPalette(hex); }));
    for (const fs::path& path : {gpl, hex, paintNet, image})
        fs::remove(path);

    // Nearest colours, and transparency
    Image picture(4, 1, 4);
    const unsigned char pixels[4][4] = {{10, 5, 0, 255}, {240, 140, 20, 255}, {200, 100, 0, 10}, {250, 120, 10, 200}};
    for (int x = 0; x < 4; ++x)
        std::copy(pixels[x], pixels[x] + 4, picture.at(x, 0));
    Palette palette{{black, orange}};
    Image indices = paletteIndices(picture, palette);
    CHECK(palette.colors.size() == 3 && palette.colors[2][3] == 0);
    CHECK(indices.at(0, 0)[0] == 0 && indices.at(1, 0)[0] == 1 && indices.at(2, 0)[0] == 2 && indices.at(3, 0)[0] == 1);
    Palette full;
    full.colors.assign(256, orange);
    CHECK(throws<std::invalid_argument>([&] { paletteIndices(picture, full); }));

    // Indexed PNGs decode to the palette's colours
    const fs::path indexed = tempFile("indexed.png");
    saveIndexedPng(indices, palette, indexed);
    Image decoded = loadImage(indexed, 4, 8);
    CHECK(decoded.width == 4 && decoded.channels == 4);
    for (int x = 0; x < 4; ++x) {
        const auto& expected = palette.colors[indices.at(x, 0)[0]];
        CHECK(std::equal(expected.begin(), expected.end(), decoded.at(x, 0)));
    }
    CHECK(paletteImage(indices, palette).pixels == decoded.pixels);
    fs::remove(indexed);

    // Median cut finds the colours of a few-colour image exactly
    Image blocks(8, 8, 3);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            const unsigned char c[3] = {(unsigned char)(x < 4 ? 200 : 30), (unsigned char)(y < 4 ? 10 : 90), 60};
            std::copy(c, c + 3, blocks.at(x, y));
        }
    Palette made = makePalette({&blocks}, 4);
    CHECK(made.colors.size() == 4);
    Image snapped = paletteImage(paletteIndices(blocks, made), made);
    CHECK(convertImage(snapped, 3, 8).pixels == blocks.pixels);
    CHECK(throws<std::invalid_argument>([&] { makePalette({&blocks}, 1); }));
}


void testShaders() {
    const int size = 32;
    TileSetInputs inputs;
    inputs.terrains = {solidImage(size, size, {0}), solidImage(size, size, {100}), solidImage(size, size, {255})};
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.colorSpace = ColorSpace::Srgb;
    options.crossings = 2;
    const TileSet set = generateTileSet(inputs, options);
    ExportInfo info;
    info.terrainNames = {"water", "sand", "grass"};

    // What the shaders compute from the mask sheet is the colour sheet: mix upwards by channel
    const Image colors = composeSheet(set, Layout::Dual, 0), mask = composeSheet(set, Layout::Dual, MASK_LAYER);
    CHECK(mask.channels == 3 && mask.width == colors.width);
    int worst = 0;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            double color = 0.0;
            const double values[3] = {0.0, 100.0, 255.0};
            for (int t = 1; t < 3; ++t) {
                const double m = mask.sample(x, y, t - 1) / 65535.0;
                color = color * (1.0 - m) + values[t] * m;
            }
            worst = std::max(worst, std::abs((int)std::lround(color) - (int)colors.at(x, y)[0]));
        }
    }
    CHECK_MSG(worst <= 1, "shader mix differs from the sheet by " << worst);

    const std::string godot = godotShader(set, info);
    CHECK(balanced(godot) && godot.find("shader_type canvas_item;") != std::string::npos);
    CHECK(godot.find("uniform sampler2D terrain_2 : source_color, repeat_enable") != std::string::npos);
    CHECK(godot.find("color = mix(color, color_1, mask.r);\n\tcolor = mix(color, color_2, mask.g);") != std::string::npos);
    CHECK(godot.find("terrain_3") == std::string::npos && godot.find("\n    ") == std::string::npos);

    const GameMakerShader gm = gameMakerShader(set, info, "shd_terrain");
    CHECK(balanced(gm.vertex) && balanced(gm.fragment) && balanced(gm.setup));
    for (const char* varying : {"varying vec2 v_vTexcoord;", "varying vec4 v_vColour;", "varying vec2 v_vWorld;"})
        CHECK(gm.vertex.find(varying) != std::string::npos && gm.fragment.find(varying) != std::string::npos);
    CHECK(gm.fragment.find("uniform sampler2D u_terrain2;") != std::string::npos &&
          gm.fragment.find("mask.g);") != std::string::npos && gm.fragment.find("u_terrain3") == std::string::npos);
    CHECK(gm.setup.find("function shd_terrain_set(_sprites, _scale = 1)") != std::string::npos &&
          gm.setup.find("_t < 3;") != std::string::npos);

    const std::string glsl = glslShader(set, info);
    CHECK(balanced(glsl) && glsl.find("#version 330 core") != std::string::npos && glsl.find("mask.g);") != std::string::npos);

    // Layered sets and more than five terrains cannot be drawn this way
    options.kind = TileKind::Blob;
    options.crossings = 1;
    const TileSet layered = generateTileSet(inputs, options);
    CHECK(throws<std::invalid_argument>([&] { godotShader(layered, info); }));
    options.kind = TileKind::Corner;
    for (int t = 0; t < 3; ++t)
        inputs.terrains.push_back(solidImage(size, size, {(unsigned char)(30 * t)}));
    options.crossings = 1;
    options.params.blend = 0.0;
    const TileSet six = generateTileSet(inputs, options);
    CHECK(throws<std::invalid_argument>([&] { glslShader(six, info); }));
}


void testTileableAndNormals() {
    // A ramp that does not tile: after makeTileable, opposite edges are as close as neighbours
    const int size = 32;
    Image ramp = solidImage(size, size, {0});
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            ramp.at(x, y)[0] = (unsigned char)(4 * x + 2 * y);
    const Image tiled = makeTileable(ramp, 8);
    CHECK(tiled.width == size && tiled.height == size);
    for (int i = 0; i < size; ++i) {
        CHECK(std::abs(tiled.at(0, i)[0] - tiled.at(size - 1, i)[0]) <= 8);
        CHECK(std::abs(tiled.at(i, 0)[0] - tiled.at(i, size - 1)[0]) <= 8);
    }
    // The middle stays as it was, and a band of 0 changes nothing
    CHECK(tiled.at(size / 2 - 4, size / 2 - 4)[0] == ramp.at(size / 2 - 4, size / 2 - 4)[0]);
    CHECK(makeTileable(ramp, 0).pixels == ramp.pixels);

    // Normal maps: plain ground faces the viewer; the top terrain stands above the bottom, so
    // where it lies above the seam the ground faces up (+green, Y up)
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.normalStrength = 2.0;
    const TileSet set = generateTileSet(solidImage(size, size, {128}), solidImage(size, size, {128}), options);
    const Image plain = set.layerImage(0, 0, NORMAL_LAYER);
    CHECK(plain.channels == 4 && plain.at(5, 5)[2] == 255 && plain.at(5, 5)[0] == 128 && plain.at(5, 5)[1] == 128);
    // Tile 12 (the bottom corners top terrain): the seam runs across the middle, rising downwards
    int sum = 0;
    const Image ramped = set.layerImage(12, 0, NORMAL_LAYER);
    for (int x = 0; x < size; ++x)
        for (int y = 0; y < size; ++y)
            sum += ramped.at(x, y)[1] - 128;
    CHECK_MSG(sum > 0, std::to_string(sum));
    // A sheet of normals is as big as the colour sheet
    CHECK(composeSheet(set, Layout::Dual, NORMAL_LAYER).width == composeSheet(set, Layout::Dual).width);
}


void testHex() {
    // Neighbours, clockwise from the east, for a cell in an even row and one in an odd row
    const int even[6][2] = {{1, 0}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}};
    const int odd[6][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 0}, {0, -1}, {1, -1}};
    for (int k = 0; k < 6; ++k)
        for (int row : {1, 2}) {
            std::vector<std::string> grid(4, "000");
            const int (*offsets)[2] = row % 2 == 0 ? even : odd;
            grid[row][1] = '1';
            grid[row + offsets[k][1]][1 + offsets[k][0]] = '1';
            CHECK(hexMask(grid, 1, row, 1) == 1 << k);
            CHECK(hexMask(grid, 1, row, 2) == 0);
        }

    const int w = 48;
    std::vector<Image> textures;
    for (int t = 0; t < 3; ++t) {
        Image image(w, w, 3);
        for (int y = 0; y < w; ++y)
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < 3; ++c)
                    image.at(x, y)[c] = (unsigned char)(30 + 100 * t + (x * 7 + y * 13 + c * 5) % 9);
        textures.push_back(image);
    }
    CHECK(throws<std::invalid_argument>([&] { generateHexSet({solidImage(15, 15, {0}), solidImage(15, 15, {9})}, {}); }));

    for (int n : {2, 3}) {
        HexOptions options;
        options.variants = 2;
        options.seed = 7;
        const HexSet set = generateHexSet(std::vector<Image>(textures.begin(), textures.begin() + n), options);
        const int h = set.tileHeight;
        CHECK(set.tileWidth == w && h % 4 == 0 && std::abs(h - w * 2.0 / std::sqrt(3.0)) <= 2.0);
        CHECK(set.layered == (n > 2));
        CHECK(hexSheetCells(set).size() == (size_t)set.variants * (1 + (n - 1) * HEX_MASKS));
        const Image sheet = composeHexSheet(set);
        CHECK(sheet.width == 8 * w && sheet.height == set.variants * (1 + 8 * (n - 1)) * h);
        const HexSet again = generateHexSet(std::vector<Image>(textures.begin(), textures.begin() + n), options);
        CHECK(again.tile(1, 1, 21).pixels == set.tile(1, 1, 21).pixels);

        // The hexagons tile the plane: every pixel lies in exactly one tile
        const Image& plain = set.tile(0, 0, 0);
        const int a = plain.channels - 1;
        auto owner = [&](int x, int y) {
            int found = -1, count = 0;
            for (int r = y / (3 * h / 4) - 2; r <= y / (3 * h / 4) + 1; ++r)
                for (int c = x / w - 2; c <= x / w + 1; ++c) {
                    const int tx = x - c * w - (r % 2 != 0 ? w / 2 : 0), ty = y - r * (3 * h / 4);
                    if (tx >= 0 && ty >= 0 && tx < w && ty < h && plain.sample(tx, ty, a) > 0) {
                        found = r * 1000 + c;
                        ++count;
                    }
                }
            return count == 1 ? found : -1;
        };
        bool once = true;
        for (int y = 2 * h; y < 5 * h; ++y)
            for (int x = 2 * w; x < 5 * w; ++x)
                once = once && owner(x, y) >= 0;
        CHECK(once);

        // A closed side shows the plain lowest terrain (or nothing, in layers) right up to it
        for (int t = 1; t < n; ++t) {
            const Image& none = set.tile(0, t, 0), & all = set.tile(0, t, HEX_MASKS - 1);
            bool edges = true, full = true;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    if (plain.sample(x, y, a) == 0)
                        continue;
                    full = full && all.sample(x, y, a) == (unsigned)all.maxValue();
                    const bool edge = x == 0 || y == 0 || x == w - 1 || y == h - 1 || plain.sample(x - 1, y, a) == 0 ||
                                      plain.sample(x + 1, y, a) == 0 || plain.sample(x, y - 1, a) == 0 ||
                                      plain.sample(x, y + 1, a) == 0;
                    if (edge)
                        for (int c = 0; c <= a; ++c)
                            edges = edges && (set.layered ? none.sample(x, y, a) == 0
                                                          : none.sample(x, y, c) == plain.sample(x, y, c));
                }
            CHECK(edges);
            CHECK(full);
        }

        // Maps are seamless: no step between tiles is larger than the steps inside them
        std::mt19937 rng(11);
        std::vector<std::string> grid(9, std::string(9, '0'));
        for (std::string& row : grid)
            for (char& c : row)
                c = (char)('0' + rng() % n);
        const Image map = renderHexMap(set, grid);
        int inside = 0, across = 0;
        bool opaque = true;
        for (int y = h; y < map.height - h; ++y)
            for (int x = w; x < map.width - w; ++x) {
                opaque = opaque && map.sample(x, y, a) == (unsigned)map.maxValue();
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{0, 1}}) {
                    int step = 0;
                    for (int c = 0; c < a; ++c)
                        step = std::max(step, std::abs((int)map.sample(x, y, c) - (int)map.sample(x + dx, y + dy, c)));
                    int& largest = owner(x, y) == owner(x + dx, y + dy) ? inside : across;
                    largest = std::max(largest, step);
                }
            }
        CHECK(opaque);
        CHECK(inside > 20);
        CHECK(across <= inside + 6 && across < 70); // a seam that breaks at a border steps by 100

        ExportInfo info;
        info.image = "hex.png";
        info.imageWidth = sheet.width;
        info.imageHeight = sheet.height;
        const std::string json = hexJson(set, info), tres = godotHexTileset(set, info);
        CHECK(json.find("\"hex\"") != std::string::npos);
        CHECK(tres.find("tile_shape = 3") != std::string::npos && tres.find("terrain_set_0/mode = 2") != std::string::npos);
        CHECK(throws<std::invalid_argument>([&] { parseSheetDescription(json); }));
    }
}

void testSheetCheck() {
    // Every pair of tiles that lies side by side in maps is a pair the check compares
    const int size = 16;
    struct Case { TileKind kind; int terrains; int crossings; Layout layout; };
    for (const Case& c : {Case{TileKind::Corner, 3, 2, Layout::Dual}, Case{TileKind::Blob, 2, 1, Layout::Blob},
                          Case{TileKind::Blob, 3, 1, Layout::Blob}, Case{TileKind::Path, 2, 1, Layout::Paths},
                          Case{TileKind::Path, 3, 1, Layout::Paths}}) {
        TileSetInputs inputs;
        for (int t = 0; t < c.terrains; ++t) {
            Image image = solidImage(size, size, {(unsigned char)(40 + 70 * t)});
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    image.at(x, y)[0] = (unsigned char)(image.at(x, y)[0] + (x * 7 + y * 13) % 11);
            inputs.terrains.push_back(image);
        }
        TileSetOptions options;
        options.params = makeParams(size, size);
        options.kind = c.kind;
        options.crossings = c.crossings;
        options.variants = 2;
        const TileSet set = generateTileSet(inputs, options);
        ExportInfo info;
        info.image = "sheet.png";
        const Image sheet = composeSheet(set, c.layout);
        info.imageWidth = sheet.width;
        info.imageHeight = sheet.height;
        const SheetDescription d = parseSheetDescription(sheetJson(set, c.layout, info));
        CHECK(d.kind == tileKindName(c.kind) && !d.tiles.empty());
        auto find = [&](const MapTile& m) -> const CheckTile* {
            for (const CheckTile& t : d.tiles)
                if (t.id == m.id && t.variant == m.variant && t.frame == 0)
                    return &t;
            return nullptr;
        };
        int missed = 0, pairs = 0;
        for (unsigned seed = 1; seed <= 4; ++seed) {
            const MapTiles tiles = mapTiles(set, randomGrid(15, 11, c.terrains, seed));
            for (const std::vector<MapTile>& layer : tiles.layers) {
                for (int r = 0; r < tiles.rows; ++r) {
                    for (int col = 0; col < tiles.columns; ++col) {
                        const MapTile& here = layer[(size_t)r * tiles.columns + col];
                        if (here.id == NO_TILE)
                            continue;
                        for (bool across : {true, false}) {
                            const int nc = col + (across ? 1 : 0), nr = r + (across ? 0 : 1);
                            if (nc >= tiles.columns || nr >= tiles.rows)
                                continue;
                            const MapTile& next = layer[(size_t)nr * tiles.columns + nc];
                            if (next.id == NO_TILE)
                                continue;
                            const CheckTile *a = find(here), *b = find(next);
                            ++pairs;
                            if (!a || !b || !tilesCanTouch(d, *a, *b, across))
                                ++missed;
                        }
                    }
                }
            }
        }
        CHECK_MSG(pairs > 100 && missed == 0, std::string(tileKindName(c.kind)) + " missed " + std::to_string(missed));
        // A generated sheet passes; a tile painted over at its edge does not
        CHECK(checkSheet(sheet, d).problems.empty());
        Image painted = convertImage(sheet, 4, 8);
        const CheckTile& victim = d.tiles[d.tiles.size() / 2];
        for (int y = victim.y; y < victim.y + size; ++y)
            for (int x = victim.x + size - 3; x < victim.x + size; ++x)
                painted.at(x, y)[0] = painted.at(x, y)[0] > 128 ? 0 : 255;
        const CheckReport report = checkSheet(painted, d);
        CHECK(!report.problems.empty() && (report.problems[0].first == &victim || report.problems[0].second == &victim));
    }
    CHECK(throws<std::invalid_argument>([] { parseSheetDescription("{\"kind\": \"corner\""); }));
    CHECK(throws<std::invalid_argument>([] { parseSheetDescription("[1, 2]"); }));
}


void testIsometric() {
    // A single tile: a 2:1 diamond, opaque inside and clear outside
    Image grey = solidImage(16, 16, {200});
    Image diamond = isometricImage(grey, 1, 1, 16);
    CHECK(diamond.width == 16 && diamond.height == 8 && diamond.channels == 2);
    int opaque = 0;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x)
            opaque += diamond.at(x, y)[1] == 255 ? 1 : 0;
    CHECK(opaque == 16 * 8 / 2 && diamond.at(8, 4)[1] == 255 && diamond.at(0, 0)[1] == 0 && diamond.at(15, 7)[1] == 0);
    CHECK(throws<std::invalid_argument>([&] { isometricImage(grey, 1, 1, 18); }));
    CHECK(throws<std::invalid_argument>([&] { isometricImage(solidImage(16, 8, {1}), 1, 1, 16); }));

    // A map of diamond tiles is exactly the projected square map: the diamonds fit together
    const int size = 32;
    Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            white.at(x, y)[0] = (unsigned char)(150 + 3 * x - y); // some texture, to catch any shift
    for (TileKind kind : {TileKind::Corner, TileKind::Blob}) {
        TileSetOptions options;
        options.params = makeParams(size, size);
        options.kind = kind;
        options.variants = 2;
        const TileSet square = generateTileSet(white, black, options);
        options.isometric = true;
        const TileSet iso = generateTileSet(white, black, options);
        CHECK(iso.isometric && iso.tileWidth == 32 && iso.tileHeight == 16 && iso.squareSize == 32 && iso.channels == 2);
        const std::vector<std::string> grid = randomGrid(7, 5, 2, 3);
        const int columns = kind == TileKind::Corner ? 6 : 7, rows = kind == TileKind::Corner ? 4 : 5;
        const Image expected = isometricImage(renderMap(square, grid), columns, rows, 32);
        CHECK_MSG(renderMap(iso, grid).pixels == expected.pixels, tileKindName(kind));
        CHECK(iso.layerImage(iso.ids[1], 0, MASK_LAYER).width == 32);
    }

    // Engines learn the shape: Godot's isometric tiles with diamond corners, Tiled's isometric grid
    TileSetOptions options;
    options.params = makeParams(size, size);
    options.isometric = true;
    options.isoWidth = 24;
    const TileSet iso = generateTileSet(white, black, options);
    CHECK(iso.tileWidth == 24 && iso.tileHeight == 12);
    ExportInfo info;
    info.image = "iso.png";
    const std::string tres = godotTileset(iso, Layout::Dual, info);
    CHECK(tres.find("tile_shape = 1\ntile_size = Vector2i(24, 12)") != std::string::npos);
    // Tile 1 (the top-left corner is the top texture) has its top corner in terrain 0 (the top)
    CHECK(tres.find("1:0/0/terrains_peering_bit/top_corner = 0\n1:0/0/terrains_peering_bit/right_corner = 1") != std::string::npos);
    CHECK(tiledTileset(iso, Layout::Dual, info).find("<grid orientation=\"isometric\" width=\"24\" height=\"12\"/>") != std::string::npos);
    CHECK(sheetJson(iso, Layout::Dual, info).find("\"projection\": \"isometric\"") != std::string::npos);
    options.kind = TileKind::Blob;
    const TileSet isoBlob = generateTileSet(white, black, options);
    CHECK(godotTileset(isoBlob, Layout::Blob, info).find("terrains_peering_bit/top_right_side") != std::string::npos);

    options.isoWidth = 22;
    CHECK(throws<std::invalid_argument>([&] { generateTileSet(white, black, options); }));
}


void testRenderedMapIsSeamless() {
    const int size = 32;
    Image white = solidImage(size, size, {255}), black = solidImage(size, size, {0});
    GradientParams params = makeParams(size, size);
    TileSet tiles = makeSet(white, black, params, 2024, ColorSpace::Srgb, 3);

    std::mt19937 rng(3);
    std::vector<std::string> corners(13, std::string(17, '.'));
    for (std::string& row : corners)
        for (char& c : row)
            c = (rng() % 2) ? 'X' : '.';
    Image map = renderMap(tiles, corners);
    CHECK(map.width == 16 * size && map.height == 12 * size);

    auto [border, interior] = mapSteps(map, size);
    CHECK_MSG(border <= interior, "border step " << border << " > interior step " << interior);

    CHECK(throws<std::invalid_argument>([&] { renderMap(tiles, {"X.", "X"}); }));
    CHECK(renderPreview(tiles).width > 0);
}


void testImageRoundTrip() {
    Image image = noiseImage(7, 5, 4, 9);
    fs::path path = tempFile("roundtrip.png");
    savePng(image, path);
    ImageInfo info = probeImage(path);
    CHECK(info.width == 7 && info.height == 5 && info.channels == 4);
    CHECK(loadImage(path).pixels == image.pixels);
    Image grey = loadImage(path, 1);
    CHECK(grey.channels == 1 && grey.pixels.size() == 35);
    fs::remove(path);
    CHECK(throws<std::runtime_error>([&] { loadImage(tempFile("does-not-exist.png")); }));
}


void testPngFormats() {
    // Every channel count at both depths, including sizes that are split into several bands
    for (int depth : {8, 16}) {
        for (int channels = 1; channels <= 4; ++channels) {
            for (auto [w, h] : {std::pair{1, 1}, std::pair{7, 5}, std::pair{1200, 700}}) {
                Image image(w, h, channels, depth);
                std::mt19937 rng((unsigned)(w * 31 + channels * 7 + depth));
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        for (int c = 0; c < channels; ++c)
                            image.setSample(x, y, c, (x * 3 + y * 5 + (rng() % 4)) % (unsigned)(image.maxValue() + 1));
                fs::path path = tempFile("formats.png");
                savePng(image, path);
                ImageInfo info = probeImage(path);
                CHECK(info.width == w && info.height == h && info.channels == channels && info.depth == depth);
                Image loaded = loadImage(path);
                CHECK_MSG(loaded.depth == depth && loaded.pixels == image.pixels,
                          "depth " << depth << " channels " << channels << " size " << w << "x" << h);
                fs::remove(path);
            }
        }
    }
}


void testConvertImage() {
    Image rgb = solidImage(2, 2, {255, 0, 0});
    Image rgba16 = convertImage(rgb, 4, 16);
    CHECK(rgba16.depth == 16 && rgba16.sample(1, 1, 0) == 65535 && rgba16.sample(1, 1, 1) == 0 &&
          rgba16.sample(1, 1, 3) == 65535);
    Image grey = convertImage(rgba16, 1, 8);
    CHECK(grey.channels == 1 && grey.sample(0, 0, 0) == 77); // red's luma, rounded
    Image back = convertImage(convertImage(rgb, 3, 16), 3, 8);
    CHECK(back.pixels == rgb.pixels);
}


void testFastDistanceMatchesReference() {
    // The fast distance field may differ from brute force only by a fraction of an 8-bit step
    float worst = 0.0f;
    for (int style = 0; style < 2; ++style) {
        for (double roughness : {0.0, 0.09, 0.4}) {
            for (double blend : {0.02, 0.08, 0.2}) {
                GradientParams params;
                params.width = 80;
                params.height = 61;
                params.style = style ? CurveStyle::Wave : CurveStyle::Walk;
                params.roughness = roughness;
                params.blend = blend;
                validateParams(params);
                for (unsigned mask = 0; mask < TILE_COUNT; ++mask) {
                    std::mt19937_64 rngA = tileRng(3, mask), rngB = tileRng(3, mask);
                    Gradient fast = generateGradient(mask, params, rngA);
                    GradientParams reference = params;
                    reference.referenceDistance = true;
                    Gradient exact = generateGradient(mask, reference, rngB);
                    for (size_t i = 0; i < fast.weights.size(); ++i)
                        worst = std::max(worst, std::abs(fast.weights[i] - exact.weights[i]));
                }
            }
        }
    }
    CHECK_MSG(worst < 0.5f / 255.0f, "worst weight difference " << worst);
}


void testSrgbEncoding() {
    // Mixing white into black in linear light must round like the exact sRGB formula
    Image white = solidImage(1, 1, {255}), black = solidImage(1, 1, {0});
    int mismatches = 0, worst = 0;
    for (int i = 1; i < 2000; ++i) {
        float r = i / 2000.0f;
        Image mixed = blendTile(white, black, constantGradient(1, 1, r), ColorSpace::Linear);
        double linear = 1.0 - r;
        double srgb = linear <= 0.0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
        int expected = (int)std::lround(srgb * 255.0);
        int got = mixed.at(0, 0)[0];
        mismatches += got != expected;
        worst = std::max(worst, std::abs(got - expected));
    }
    CHECK_MSG(worst <= 1 && mismatches <= 2, mismatches << " mismatches, worst " << worst);

    // 16-bit blending keeps the extra precision
    Image red16 = convertImage(solidImage(2, 2, {255, 0, 0}), 3, 16);
    Image green16 = convertImage(solidImage(2, 2, {0, 255, 0}), 3, 16);
    Image mid = blendTile(red16, green16, constantGradient(2, 2, 0.5f), ColorSpace::Linear);
    CHECK(mid.depth == 16 && std::abs((int)mid.sample(0, 0, 0) - 48192) <= 1); // sRGB of 0.5 is 0.73536
    CHECK(blendTile(red16, green16, constantGradient(2, 2, 0.0f)).pixels == red16.pixels);
    CHECK(throws<std::invalid_argument>([&] { blendTile(red16, solidImage(2, 2, {0, 255, 0}), constantGradient(2, 2, 0.5f)); }));
}


void testSettings() {
    Settings s;
    applySetting(s, "seam", "0.3");
    CHECK(!s.seam.pixels && s.seam.value == 0.3);
    applySetting(s, "seam", " 24px ");
    CHECK(s.seam.pixels && s.seam.value == 24.0);
    applySetting(s, "blend", "6PX");
    CHECK(s.blend.pixels && s.blend.value == 6.0);
    applySetting(s, "curve", "Wave");
    CHECK(s.curve == CurveStyle::Wave);
    applySetting(s, "diagonals", "bottom");
    CHECK(s.diagonals == DiagonalConnect::Bottom);
    applySetting(s, "colorspace", "srgb");
    CHECK(s.colorSpace == ColorSpace::Srgb);
    applySetting(s, "curve", "fractal");
    applySetting(s, "scale", "12px");
    applySetting(s, "octaves", "3");
    CHECK(s.curve == CurveStyle::Fractal && s.scale.pixels && s.scale.value == 12.0 && s.octaves == 3);
    applySetting(s, "height", "0.4");
    applySetting(s, "dither", "Noise");
    CHECK(s.height == 0.4 && s.dither == Dither::Noise);
    CHECK(throws<std::invalid_argument>([&] { applySetting(s, "height", "-1"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(s, "dither", "floyd"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(s, "seam", "abc"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(s, "seam", "0.3x"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(s, "curve", "zigzag"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(s, "nonsense", "1"); }));

    // Files written for the original program still load, in pixels
    fs::path legacy = tempFile("legacy.txt");
    {
        std::ofstream out(legacy);
        out << "The parser only looks for lines with equal signs, so comments can exist.\n"
               "sampleCount = 129\nseamHeight = 64\nsteepness = 10\nvariance = 5\n";
    }
    Settings fromLegacy;
    loadSettingsFile(fromLegacy, legacy);
    CHECK(fromLegacy.seam.pixels && fromLegacy.seam.value == 64.0);
    CHECK(fromLegacy.blend.pixels && fromLegacy.blend.value == 10.0);
    CHECK(fromLegacy.samples == 129 && fromLegacy.roughnessIsLegacyVariance);
    std::vector<std::string> warnings;
    GradientParams p = resolveSettings(fromLegacy, 128, 128, warnings);
    CHECK(p.seam == 0.5 && std::abs(p.blend - 10.0 / 128) < 1e-12);
    CHECK(std::abs(p.roughness - 0.09) < 0.001);
    CHECK(warnings.empty());
    fs::remove(legacy);

    // Bad lines report file and line
    fs::path bad = tempFile("bad.txt");
    {
        std::ofstream out(bad);
        out << "# comment = ignored\nseam = 0.4\nblend = wide\n";
    }
    Settings badSettings;
    std::string message;
    try {
        loadSettingsFile(badSettings, bad);
    } catch (const std::runtime_error& e) {
        message = e.what();
    }
    CHECK_MSG(message.find(":3:") != std::string::npos, message);
    fs::remove(bad);

    // Pixel lengths are checked against the tile
    Settings tooBig;
    applySetting(tooBig, "seam", "64px");
    CHECK(throws<std::invalid_argument>([&] { resolveSettings(tooBig, 32, 32, warnings); }));

    // Written settings load back to the same values
    Settings original;
    applySetting(original, "seam", "0.35");
    applySetting(original, "blend", "5px");
    applySetting(original, "curve", "wave");
    applySetting(original, "waves", "6");
    applySetting(original, "scale", "0.2");
    applySetting(original, "edge-color", "#FF800040");
    applySetting(original, "edge-offset", "-2px");
    applySetting(original, "cliff", "0.1");
    applySetting(original, "cliff-shade", "0.25");
    CHECK(original.edgeColor[0] == 1.0 && std::abs(original.edgeColor[1] - 128 / 255.0) < 1e-12 &&
          std::abs(original.edgeColor[3] - 64 / 255.0) < 1e-12);
    CHECK(throws<std::invalid_argument>([&] { applySetting(original, "edge-color", "red"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(original, "shade", "2"); }));
    CHECK(throws<std::invalid_argument>([&] { applySetting(original, "cliff", "-0.1"); }));
    fs::path written = tempFile("written.txt");
    writeSettingsFile(original, written);
    Settings reloaded;
    loadSettingsFile(reloaded, written);
    CHECK(reloaded.seam.value == 0.35 && !reloaded.seam.pixels);
    CHECK(reloaded.blend.value == 5.0 && reloaded.blend.pixels);
    CHECK(reloaded.curve == CurveStyle::Wave && reloaded.waves == 6 && reloaded.scale.value == 0.2);
    CHECK(reloaded.edgeColor == original.edgeColor && reloaded.edgeOffset.value == -2.0 && reloaded.edgeOffset.pixels);
    CHECK(reloaded.cliff.value == 0.1 && reloaded.cliffShade == 0.25);
    fs::remove(written);
}


void testCommandLine() {
    CliOptions o = parse({"-t", "a.png", "--bottom", "b.png", "-o", "out.png", "--seed", "42", "--seam=0.4",
                          "--blend", "-1", "--layout", "legacy", "--count", "3", "--split", "--preview", "p.png"});
    CHECK(o.top == "a.png" && o.bottom == "b.png" && o.output == "out.png");
    CHECK(o.seed && *o.seed == 42);
    CHECK(o.layout == Layout::Legacy && o.count == 3 && o.split && o.preview == "p.png");
    CHECK(o.settings.size() == 2);
    CHECK(o.settings[0].first == "seam" && o.settings[0].second == "0.4");
    CHECK(o.settings[1].first == "blend" && o.settings[1].second == "-1"); // negative values are values

    CHECK(parse({"-h"}).help);
    CHECK(parse({"--help"}).help);
    CHECK(parse({"--version"}).version);
    CHECK(throws<UsageError>([] { parse({"--bogus", "1"}); }));
    CHECK(throws<UsageError>([] { parse({"-x"}); }));
    CHECK(throws<UsageError>([] { parse({"stray"}); }));
    CHECK(throws<UsageError>([] { parse({"-t"}); }));
    CHECK(throws<UsageError>([] { parse({"--seed", "-5"}); }));
    CHECK(throws<UsageError>([] { parse({"--seed", "12ab"}); }));
    CHECK(throws<UsageError>([] { parse({"--count", "0"}); }));
    CHECK(throws<UsageError>([] { parse({"--layout", "grid"}); }));
    CHECK(parse({"--variants", "4"}).variants == 4);
    CliOptions maps = parse({"--map", "normal=a.png,b.png", "--map=rough:data=c d.png,e.png", "--mask"});
    CHECK(maps.mask && maps.maps.size() == 2);
    CHECK(maps.maps[0].name == "normal" && !maps.maps[0].kind && (maps.maps[0].paths == std::vector<fs::path>{"a.png", "b.png"}));
    CHECK(maps.maps[1].name == "rough" && maps.maps[1].kind == MapKind::Data && maps.maps[1].paths[0] == "c d.png");
    CliOptions terrains = parse({"--terrain", "a.png", "--terrain", "none", "--heights", "x.png,y.png", "--json", "t.json"});
    CHECK((terrains.terrains == std::vector<fs::path>{"a.png", "none"}) && terrains.heights.size() == 2 && terrains.json == "t.json");
    CHECK(throws<UsageError>([] { parse({"--heights", "x.png,,y.png"}); }));
    CHECK(throws<UsageError>([] { parse({"--map", "normal=a.png"}); }));
    CHECK(throws<UsageError>([] { parse({"--map", "mask=a.png,b.png"}); }));
    CHECK(throws<UsageError>([] { parse({"--map", "n:shiny=a.png,b.png"}); }));
    CHECK(throws<UsageError>([] { parse({"--map", "bad/name=a.png,b.png"}); }));
    CHECK(throws<UsageError>([] { parse({"--variants", "0"}); }));
    CHECK(throws<UsageError>([] { parse({"--split=yes"}); }));
    CHECK(parse({"--depth", "16"}).depth == 16);
    CHECK(throws<UsageError>([] { parse({"--depth", "12"}); }));
}

/** A smooth, deterministic test texture; `flip` gives a different one */
Image patternImage(int size, int channels, int depth, bool flip) {
    Image image(size, size, channels, depth);
    const unsigned max = (unsigned)image.maxValue();
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            double u = (double)x / (size - 1), v = (double)y / (size - 1);
            double values[4] = {flip ? 1.0 - u : u, flip ? v * 0.5 : 1.0 - v, 0.5 + 0.5 * std::sin(6.0 * (u + v)), 1.0};
            for (int c = 0; c < channels; ++c)
                image.setSample(x, y, c, (unsigned)std::lround(values[c] * max));
        }
    }
    return image;
}


/**
 * Compares sheets with reference images in test/golden, so unintended changes to the output are
 * caught. Run with CT_UPDATE_GOLDEN=1 to write the references after an intended change. Other
 * platforms' maths libraries may round a few samples differently, so a few small differences
 * are allowed.
 */
void testGoldenImages() {
    const fs::path folder = fs::path(CT_SOURCE_DIR) / "test" / "golden";
    const bool update = std::getenv("CT_UPDATE_GOLDEN") != nullptr;

    struct Case {
        const char* name;
        Layout layout;
        int depth;
        int layer;
        std::function<void(Settings&)> adjust;
    };
    const Case cases[] = {
        {"dual_walk", Layout::Dual, 8, 0, [](Settings&) {}},
        {"dual_wave_hard_edge", Layout::Dual, 8, 0, [](Settings& s) { s.curve = CurveStyle::Wave; s.blend = {0.0, false}; }},
        {"dual_fractal_mask", Layout::Dual, 8, MASK_LAYER, [](Settings& s) { s.curve = CurveStyle::Fractal; }},
        {"gamemaker_height", Layout::GameMaker, 8, 0, [](Settings& s) { s.height = 0.5; }},
        {"blob_dither_16bit", Layout::Blob, 16, 0, [](Settings& s) { s.dither = Dither::Ordered; s.blend = {0.15, false}; }},
        {"rpgmaker_srgb", Layout::RpgMaker, 8, 0, [](Settings& s) { s.colorSpace = ColorSpace::Srgb; s.roughness = 0.15; }},
    };
    for (const Case& c : cases) {
        Settings settings;
        c.adjust(settings);
        std::vector<std::string> warnings;
        TileSetOptions options;
        options.params = resolveSettings(settings, 32, 32, warnings);
        options.seed = 2024;
        options.kind = layoutInfo(c.layout).kind;
        options.colorSpace = settings.colorSpace;
        options.weights = weightOptions(settings);
        TileSet set = generateTileSet(patternImage(32, 3, c.depth, false), patternImage(32, 3, c.depth, true), options);
        Image sheet = composeSheet(set, c.layout, c.layer);

        const fs::path path = folder / (std::string(c.name) + ".png");
        if (update) {
            fs::create_directories(folder);
            savePng(sheet, path);
            std::cout << "  wrote " << path.string() << std::endl;
            continue;
        }
        if (!fs::exists(path)) {
            CHECK_MSG(false, path.string() << " is missing; run the tests with CT_UPDATE_GOLDEN=1 to create it");
            continue;
        }
        Image golden = loadImage(path);
        if (golden.width != sheet.width || golden.height != sheet.height || golden.channels != sheet.channels ||
            golden.depth != sheet.depth) {
            CHECK_MSG(false, c.name << ": size or format differs from " << path.string());
            continue;
        }
        const unsigned step = sheet.depth == 16 ? 257 : 1;
        size_t samples = 0, differing = 0, large = 0;
        for (int y = 0; y < sheet.height; ++y) {
            for (int x = 0; x < sheet.width; ++x) {
                for (int ch = 0; ch < sheet.channels; ++ch) {
                    unsigned a = sheet.sample(x, y, ch), b = golden.sample(x, y, ch);
                    unsigned diff = a > b ? a - b : b - a;
                    ++samples;
                    differing += diff > 0;
                    large += diff > step;
                }
            }
        }
        CHECK_MSG(differing <= samples / 50 && large <= samples / 500,
                  c.name << ": " << differing << " of " << samples << " samples differ from " << path.string() << " ("
                         << large << " by more than one step)");
    }
}

} // namespace


int main() {
    const std::pair<const char*, void (*)()> tests[] = {
        {"tiles are seamless", testTilesAreSeamless},
        {"crossings are seamless", testCrossingsAreSeamless},
        {"corner pixels are pure", testCornerPixelsArePure},
        {"seam crosses at seam distance", testSeamCrossesAtSeamDistance},
        {"determinism", testDeterminism},
        {"generated sizes", testGeneratedSizes},
        {"base tiles are exact copies", testBaseTilesAreExactCopies},
        {"variants", testVariants},
        {"blob tiles", testBlobTiles},
        {"gamemaker layouts", testGameMakerLayouts},
        {"rpg maker layouts", testRpgMakerLayouts},
        {"exports", testExports},
        {"golden images", testGoldenImages},
        {"validate params", testValidateParams},
        {"blending", testBlending},
        {"hard edges and dithering", testHardEdgesAndDithering},
        {"height blending", testHeightBlending},
        {"maps and mask", testMapsAndMask},
        {"rendered map is seamless", testRenderedMapIsSeamless},
        {"terrains and crossings", testTerrainsAndCrossings},
        {"padding", testPadding},
        {"scripts", testScripts},
        {"paths", testPathTiles},
        {"decorations", testDecorations},
        {"guided seams", testGuidedSeams},
        {"patches", testPatches},
        {"tile seeds", testTileSeeds},
        {"palettes", testPalettes},
        {"shaders", testShaders},
        {"isometric", testIsometric},
        {"tileable and normals", testTileableAndNormals},
        {"sheet check", testSheetCheck},
        {"hexagonal tiles", testHex},
        {"image round trip", testImageRoundTrip},
        {"png formats", testPngFormats},
        {"convert image", testConvertImage},
        {"fast distance matches reference", testFastDistanceMatchesReference},
        {"srgb encoding", testSrgbEncoding},
        {"settings", testSettings},
        {"command line", testCommandLine},
    };
    for (const auto& [name, test] : tests) {
        int before = failures;
        try {
            test();
        } catch (const std::exception& e) {
            ++failures;
            std::cerr << "Unexpected exception: " << e.what() << std::endl;
        }
        std::cout << (failures == before ? "PASS " : "FAIL ") << name << std::endl;
    }
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures == 0 ? 0 : 1;
}

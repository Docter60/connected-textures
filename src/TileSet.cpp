/**
 * @file TileSet.cpp
 *
 * TileSet implementation file
 */
#include "TileSet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

#include "Parallel.h"

namespace ct {

namespace {

constexpr double PI = 3.14159265358979323846;

/** The corners at the two ends of each edge (top, right, bottom, left), as corner indices */
constexpr int EDGE_ENDS[4][2] = {{0, 1}, {1, 3}, {2, 3}, {0, 2}};

/** Corner index (top-left, top-right, bottom-left, bottom-right) to corner bit */
constexpr unsigned CORNER_BITS[4] = {CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR};

int power(int base, int exponent) {
    int result = 1;
    for (int i = 0; i < exponent; ++i)
        result *= base;
    return result;
}

} // namespace


size_t TileSet::index(int id, int variant, int frame) const {
    if (!has(id) || variant < 0 || variant >= variants || frame < 0 || frame >= frames)
        throw std::out_of_range("TileSet: no tile " + std::to_string(id) + " in variant " + std::to_string(variant) +
                                ", frame " + std::to_string(frame));
    return ((size_t)frame * variants + variant) * ids.size() + (size_t)slot_[id];
}


std::mt19937_64 tileVariantRng(uint64_t seed, int id, int variant) {
    if (variant == 0)
        return tileRng(seed, (unsigned)id);
    std::seed_seq seq{(uint32_t)seed, (uint32_t)(seed >> 32), (uint32_t)id, (uint32_t)variant};
    return std::mt19937_64(seq);
}


namespace {

/** Random generator for one seam layer of a tile in sets beyond the original two-terrain ones */
/** layerRng's layer for the patches of plain tiles */
constexpr int PATCH_SALT = 1000;

std::mt19937_64 layerRng(uint64_t seed, int id, int variant, int layer) {
    std::seed_seq seq{(uint32_t)seed, (uint32_t)(seed >> 32), (uint32_t)id, (uint32_t)variant, (uint32_t)layer,
                      0x6c617972u};
    return std::mt19937_64(seq);
}

} // namespace


Image TileSet::layerImage(int id, int variant, int layer, int frame) const {
    if (layer == MASK_LAYER) {
        const std::vector<Gradient>& seams = weights_[index(id, variant, frame)];
        std::vector<const Gradient*> pointers;
        for (const Gradient& g : seams)
            pointers.push_back(&g);
        return isometric ? isometricImage(weightImage(pointers), 1, 1, tileWidth) : weightImage(pointers);
    }
    if (layer == NORMAL_LAYER)
        return normalImage(id, variant, frame);
    if (layer < 0 || layer >= layerCount())
        throw std::out_of_range("TileSet: no layer " + std::to_string(layer));
    return layers_[layer][index(id, variant, frame)];
}


Image TileSet::normalImage(int id, int variant, int frame) const {
    const Image color = convertImage(image(id, variant, frame), 4, 8);
    // How high the ground stands, 0 to 1: the terrains above the lowest that each pixel shows
    const std::vector<Gradient>& seams = weights_[index(id, variant, frame)];
    const Gradient& first = seams.at(0);
    const double levels = layered ? 1.0 : std::max(1, terrains - 1);
    const double base = layered && id != BLOB_EMPTY ? (blobTerrain(id) - 1) / std::max(1.0, terrains - 1.0) : 0.0;
    Image square(first.width, first.height, 1, 16);
    for (int y = 0; y < first.height; ++y) {
        for (int x = 0; x < first.width; ++x) {
            double level = 0.0;
            for (const Gradient& g : seams)
                level += 1.0 - g.at(x, y);
            if (layered)
                level = id == BLOB_EMPTY ? 0.0 : base + level / std::max(1.0, terrains - 1.0);
            else
                level /= levels;
            square.setSample(x, y, 0, (unsigned)std::lround(std::clamp(level, 0.0, 1.0) * 65535.0));
        }
    }
    // Isometric tiles: the level on the diamond, whose alpha marks the pixels on the ground
    const Image levelImage = isometric ? isometricImage(square, 1, 1, tileWidth) : square;
    const int w = color.width, h = color.height;
    const double size = isometric ? squareSize : std::min(w, h);
    const double strength = normalStrength;
    std::vector<double> height((size_t)w * h, 0.0);
    std::vector<char> ground((size_t)w * h, 1);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = (size_t)y * w + x;
            if (isometric)
                ground[i] = levelImage.sample(x, y, 1) > 0;
            const unsigned char* p = color.at(x, y);
            const double luminance = (0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]) / 255.0;
            // In pixels: a terrain stands a twentieth of a tile above the one below
            height[i] = levelImage.sample(x, y, 0) / 65535.0 * size * 0.05 * std::max(1, terrains - 1) + luminance * size * 0.02;
            if (p[3] == 0 && !layered)
                ground[i] = 0;
        }
    }
    // Slopes: central differences, one-sided at the tile's edges and the edges of the ground
    // (so they match the neighbouring tile's), smoothed across
    auto on = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && ground[(size_t)y * w + x]; };
    auto value = [&](int x, int y) { return height[(size_t)y * w + x]; };
    auto slope = [&](int x, int y, int sx, int sy) {
        if (!on(x, y))
            return 0.0;
        const bool before = on(x - sx, y - sy), after = on(x + sx, y + sy);
        if (before && after)
            return (value(x + sx, y + sy) - value(x - sx, y - sy)) / 2.0;
        if (after)
            return value(x + sx, y + sy) - value(x, y);
        if (before)
            return value(x, y) - value(x - sx, y - sy);
        return 0.0;
    };
    auto smoothed = [&](int x, int y, int sx, int sy) {
        // [1 2 1] across the slope's direction, over the pixels on the ground
        const int px = sy, py = sx;
        double sum = 2.0 * slope(x, y, sx, sy), weights = 2.0;
        for (int side : {-1, 1}) {
            if (on(x + side * px, y + side * py)) {
                sum += slope(x + side * px, y + side * py, sx, sy);
                weights += 1.0;
            }
        }
        return sum / weights;
    };
    Image out(w, h, 4, 8);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const double dx = smoothed(x, y, 1, 0), dy = smoothed(x, y, 0, 1);
            // Image y points down and the map's y up: the normal leans away from the rise
            double nx = -dx * strength, ny = dy * strength, nz = 1.0;
            const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= length;
            ny /= length;
            nz /= length;
            unsigned char* q = out.at(x, y);
            q[0] = (unsigned char)std::lround((nx * 0.5 + 0.5) * 255.0);
            q[1] = (unsigned char)std::lround((ny * 0.5 + 0.5) * 255.0);
            q[2] = (unsigned char)std::lround((nz * 0.5 + 0.5) * 255.0);
            q[3] = color.at(x, y)[3];
        }
    }
    return out;
}


const Gradient& TileSet::weights(int id, int variant, int frame, int terrain) const {
    const std::vector<Gradient>& seams = weights_[index(id, variant, frame)];
    const int seam = layered ? 0 : terrain - 1;
    if (seam < 0 || seam >= (int)seams.size())
        throw std::out_of_range("TileSet: no seam for terrain " + std::to_string(terrain));
    return seams[seam];
}


CornerTile TileSet::cornerTile(int id) const {
    if (kind != TileKind::Corner || id < 0)
        throw std::invalid_argument("cornerTile: not a corner tile id");
    CornerTile tile;
    const int cornerCount = power(terrains, 4);
    int corners = id % cornerCount, edges = id / cornerCount;
    for (int& c : tile.corners) {
        c = corners % terrains;
        corners /= terrains;
    }
    for (int& e : tile.edges) {
        e = edges % crossings;
        edges /= crossings;
    }
    return tile;
}


int TileSet::cornerId(const CornerTile& tile) const {
    if (kind != TileKind::Corner)
        return NO_TILE;
    int corners = 0, edges = 0;
    for (int c = 3; c >= 0; --c) {
        if (tile.corners[c] < 0 || tile.corners[c] >= terrains)
            return NO_TILE;
        corners = corners * terrains + tile.corners[c];
    }
    for (int e = 3; e >= 0; --e) {
        if (tile.edges[e] < 0 || tile.edges[e] >= crossings)
            return NO_TILE;
        edges = edges * crossings + tile.edges[e];
    }
    int id = corners + power(terrains, 4) * edges;
    return has(id) ? id : NO_TILE;
}


int reduceBlobMask(int n) {
    n &= 255;
    if (!(n & BLOB_N) || !(n & BLOB_E))
        n &= ~BLOB_NE;
    if (!(n & BLOB_S) || !(n & BLOB_E))
        n &= ~BLOB_SE;
    if (!(n & BLOB_S) || !(n & BLOB_W))
        n &= ~BLOB_SW;
    if (!(n & BLOB_N) || !(n & BLOB_W))
        n &= ~BLOB_NW;
    return n;
}


const std::vector<int>& blobTiles() {
    // GameMaker's 47-tile template, slot by slot, as the neighbours that are bottom texture
    static const std::vector<int> tiles = [] {
        constexpr int N = BLOB_N, NE = BLOB_NE, E = BLOB_E, SE = BLOB_SE, S = BLOB_S, SW = BLOB_SW, W = BLOB_W,
                      NW = BLOB_NW;
        std::vector<int> empty;
        for (int corners = 0; corners < 16; ++corners) // slots 0-15: every side filled
            empty.push_back((corners & 1 ? NW : 0) | (corners & 2 ? NE : 0) | (corners & 4 ? SE : 0) |
                            (corners & 8 ? SW : 0));
        const int rest[] = {
            W, W | NE, W | SE, W | NE | SE,         // 16-19
            N, N | SE, N | SW, N | SE | SW,         // 20-23
            E, E | SW, E | NW, E | NW | SW,         // 24-27
            S, S | NW, S | NE, S | NW | NE,         // 28-31
            W | E, N | S,                           // 32-33
            N | W, N | W | SE, N | E, N | E | SW,   // 34-37
            S | E, S | E | NW, S | W, S | W | NE,   // 38-41
            255 & ~S, 255 & ~E, 255 & ~N, 255 & ~W, // 42-45: only one side filled
            255,                                    // 46: isolated
        };
        empty.insert(empty.end(), std::begin(rest), std::end(rest));
        std::vector<int> result;
        for (int e : empty)
            result.push_back(reduceBlobMask(255 & ~e));
        return result;
    }();
    return tiles;
}


const std::vector<int>& pathTiles() {
    static const std::vector<int> tiles = [] {
        std::vector<int> result;
        for (int sides = 0; sides < 16; ++sides)
            result.push_back(((sides & 1) ? BLOB_N : 0) | ((sides & 2) ? BLOB_E : 0) | ((sides & 4) ? BLOB_S : 0) |
                             ((sides & 8) ? BLOB_W : 0));
        return result;
    }();
    return tiles;
}


GradientParams quarterParams(const GradientParams& params) {
    GradientParams quarter = params;
    quarter.width = params.width / 2;
    quarter.height = params.height / 2;
    quarter.blend = params.blend * 2.0;
    quarter.roughness = params.roughness * 2.0;
    quarter.scale = params.scale * 2.0;
    quarter.reach = params.reach * 2.0;
    quarter.spread = params.spread * 2.0;
    quarter.cliff = params.cliff * 2.0;
    return quarter;
}


namespace {

/**
 * The corner masks of the four quarter tiles of a blob tile, in the order top-left, top-right,
 * bottom-left, bottom-right. A blob tile is cut into quarters by its centre lines; each quarter is
 * a corner tile whose corners are the cell centre, two edge midpoints and a cell corner. The cell
 * centre is top texture, an edge midpoint is top where the neighbour across that edge is, and a
 * cell corner is top where all three neighbours around it are.
 */
std::array<int, 4> blobQuarters(int id) {
    const bool n = id & BLOB_N, e = id & BLOB_E, s = id & BLOB_S, w = id & BLOB_W;
    const bool ne = id & BLOB_NE, se = id & BLOB_SE, sw = id & BLOB_SW, nw = id & BLOB_NW;
    auto mask = [](bool tl, bool tr, bool bl, bool br) {
        return (tl ? (int)CORNER_TL : 0) | (tr ? (int)CORNER_TR : 0) | (bl ? (int)CORNER_BL : 0) |
               (br ? (int)CORNER_BR : 0);
    };
    return {mask(nw, n, w, true), mask(n, ne, true, e), mask(w, true, sw, s), mask(true, e, s, se)};
}


/** Copies a quarter gradient (weights and distances) into a quarter of a whole tile's gradient */
void placeQuarter(Gradient& g, const Gradient& part, int ox, int oy) {
    const int hw = part.width, hh = part.height;
    for (int y = 0; y < hh; ++y) {
        std::copy_n(part.weights.begin() + (size_t)y * hw, hw, g.weights.begin() + (size_t)(oy + y) * g.width + ox);
        if (!part.distance.empty()) {
            // Quarter distances are in quarter tile lengths; whole tiles are twice as long
            for (int x = 0; x < hw; ++x)
                g.distance[(size_t)(oy + y) * g.width + ox + x] = 0.5f * part.distance[(size_t)y * hw + x];
        }
    }
}


/** The weights of a blob tile, from the quarter tiles of one variant (indexed by corner mask) */
Gradient blobGradient(int mask, const Gradient* quarters, int width, int height) {
    Gradient g;
    g.width = width;
    g.height = height;
    const bool distance = !quarters[0].distance.empty();
    if (mask == BLOB_EMPTY) {
        g.weights.assign((size_t)width * height, 1.0f);
        if (distance)
            g.distance.assign((size_t)width * height, 0.5f * quarters[0].distance[0]);
        return g;
    }
    g.weights.resize((size_t)width * height);
    if (distance)
        g.distance.resize((size_t)width * height);
    const std::array<int, 4> masks = blobQuarters(mask);
    const int hw = width / 2, hh = height / 2;
    for (int q = 0; q < 4; ++q)
        placeQuarter(g, quarters[masks[q]], (q % 2) * hw, (q / 2) * hh);
    return g;
}


/** An image moved by (dx, dy) pixels, wrapping around */
Image shiftImage(const Image& image, int dx, int dy) {
    if (image.empty() || (dx == 0 && dy == 0))
        return image;
    Image out(image.width, image.height, image.channels, image.depth);
    const size_t bytes = image.bytesPerPixel();
    for (int y = 0; y < image.height; ++y) {
        int sy = ((y - dy) % image.height + image.height) % image.height;
        for (int x = 0; x < image.width; ++x) {
            int sx = ((x - dx) % image.width + image.width) % image.width;
            std::copy_n(image.at(sx, sy), bytes, out.at(x, y));
        }
    }
    return out;
}


/** All ids of a corner tile set, by corner index and then by the crossings of the crossed edges */
std::vector<int> cornerIds(int terrains, int crossings) {
    std::vector<int> ids;
    const int cornerCount = power(terrains, 4);
    for (int index = 0; index < cornerCount; ++index) {
        int corners[4];
        for (int c = 0, rest = index; c < 4; ++c, rest /= terrains)
            corners[c] = rest % terrains;
        std::vector<int> crossed;
        for (int e = 0; e < 4; ++e)
            if (corners[EDGE_ENDS[e][0]] != corners[EDGE_ENDS[e][1]])
                crossed.push_back(e);
        const int combinations = power(crossings, (int)crossed.size());
        for (int combination = 0; combination < combinations; ++combination) {
            int edges = 0;
            for (size_t i = 0, rest = combination; i < crossed.size(); ++i, rest /= crossings)
                edges += (int)(rest % crossings) * power(crossings, crossed[i]);
            ids.push_back(index + cornerCount * edges);
        }
    }
    return ids;
}

} // namespace


TileSet generateTileSet(const TileSetInputs& inputs, const TileSetOptions& options) {
    const int n = (int)inputs.terrains.size();
    if (n < 2)
        throw std::invalid_argument("A tile set needs at least two terrains");
    if (n > 8)
        throw std::invalid_argument("A tile set can have at most eight terrains");
    const Image* reference = nullptr;
    for (const Image& terrain : inputs.terrains) {
        if (terrain.empty())
            continue;
        if (!reference)
            reference = &terrain;
        else if (terrain.width != reference->width || terrain.height != reference->height)
            throw std::invalid_argument("The textures do not share the same dimensions");
        else if (terrain.channels != reference->channels || terrain.depth != reference->depth)
            throw std::invalid_argument("The textures must have the same channel count and depth");
    }
    if (!reference)
        throw std::invalid_argument("At least one terrain needs a texture");
    const int width = reference->width, height = reference->height;
    if (options.params.width != width || options.params.height != height)
        throw std::invalid_argument("Gradient size does not match the images");
    if (options.variants < 1 || options.frames < 1)
        throw std::invalid_argument("A tile set needs at least one variant and one frame");
    if (options.crossings < 1 || options.crossings > 4)
        throw std::invalid_argument("crossings must be between 1 and 4");
    if (options.crossings > 1 && options.kind != TileKind::Corner)
        throw std::invalid_argument("Several crossings per edge need corner tiles");
    if (options.crossings > 1 && !(options.crossingSpread > 0.0))
        throw std::invalid_argument("Several crossings per edge need a crossing spread above 0");
    if (!(options.tide >= 0.0))
        throw std::invalid_argument("tide must not be negative");
    if (!(options.follow >= 0.0 && options.follow <= 1.0))
        throw std::invalid_argument("follow must be between 0 and 1");
    if (options.isometric && width != height)
        throw std::invalid_argument("Isometric tiles are made from square tiles");
    if (options.isometric && options.isoWidth % 4 != 0)
        throw std::invalid_argument("The width of isometric tiles must be a multiple of 4");
    if (options.follow > 0.0 && options.kind != TileKind::Corner)
        throw std::invalid_argument("Seams follow the textures in corner tiles only");
    if (!options.tileSeeds.empty() && options.kind != TileKind::Corner)
        throw std::invalid_argument("Tile seeds are for corner tiles (blob and path tiles share their quarters)");
    auto seedOf = [&](int id) {
        auto found = options.tileSeeds.find(id);
        return found != options.tileSeeds.end() ? found->second : options.seed;
    };
    for (const MapLayer& map : inputs.maps) {
        if ((int)map.images.size() != n)
            throw std::invalid_argument("The " + map.name + " maps need an image for every terrain");
        for (const Image& image : map.images) {
            if (image.width != width || image.height != height)
                throw std::invalid_argument("The " + map.name + " maps must be the same size as the textures");
            if (image.channels != map.images[0].channels || image.depth != map.images[0].depth)
                throw std::invalid_argument("The " + map.name + " maps must have the same channel count and depth");
        }
    }

    TileSet set;
    set.kind = options.kind;
    set.terrains = n;
    set.crossings = options.crossings;
    set.layered = options.kind != TileKind::Corner && n > 2;
    set.variants = options.variants;
    set.frames = options.frames;
    set.normalStrength = options.normalStrength;
    set.tileWidth = width;
    set.tileHeight = height;
    set.depth = reference->depth;
    for (const MapLayer& map : inputs.maps)
        set.mapNames.push_back(map.name);

    // Transparent terrains and layered sets need an alpha channel
    bool transparent = set.layered;
    for (const Image& terrain : inputs.terrains)
        transparent = transparent || terrain.empty();
    int channels = reference->channels;
    if (transparent && (channels == 1 || channels == 3))
        ++channels;
    set.channels = channels;
    std::vector<Image> terrains;
    for (const Image& terrain : inputs.terrains)
        terrains.push_back(terrain.empty() ? Image(width, height, channels, set.depth)
                                           : convertImage(terrain, channels, set.depth));
    std::vector<MapLayer> maps = inputs.maps;
    if (set.layered) {
        for (MapLayer& map : maps)
            for (Image& image : map.images)
                if (image.channels == 1 || image.channels == 3)
                    image = convertImage(image, image.channels + 1, image.depth);
    }

    // Heights for height blending and guided seams: given, or the textures' brightness
    std::vector<HeightMap> heights(n);
    if (options.weights.height > 0.0 || options.follow > 0.0) {
        for (int t = 0; t < n; ++t)
            heights[t] = t < (int)inputs.heights.size() && !inputs.heights[t].empty() ? inputs.heights[t]
                                                                                        : heightMap(terrains[t]);
    }

    // Seam crossings: where choice c of `crossings` crosses in frame f
    GradientParams params = options.params;
    params.spread = std::max(params.spread, (options.crossings > 1 ? options.crossingSpread : 0.0) + options.tide);
    const Decoration& decoration = options.decoration;
    if (decoration.any()) {
        params.signedDistance = true;
        params.reach = std::max(params.reach, decoration.reach());
        params.cliff = std::max(params.cliff, decoration.cliff);
    }
    validateParams(params);
    if (params.reach < decoration.reach() - 1e-9)
        throw std::invalid_argument("The edge band and shade reach too far from the seam for these tiles; make them "
                                    "narrower, or move the seam towards 0.5");
    // Decoration textures in the tiles' format
    Decoration decorate = decoration;
    for (Image* texture : {&decorate.edgeTexture, &decorate.cliffTexture})
        if (!texture->empty())
            *texture = convertImage(*texture, channels, set.depth);
    auto crossingAt = [&](int choice, int frame) {
        double c = params.seam;
        if (options.crossings > 1)
            c += options.crossingSpread * (2.0 * choice / (options.crossings - 1) - 1.0);
        if (options.frames > 1)
            c += options.tide * std::sin(2.0 * PI * frame / options.frames);
        return c;
    };
    auto frameParams = [&](const GradientParams& base, int frame) {
        GradientParams p = base;
        p.phase = options.frames > 1 ? (double)frame / options.frames : -1.0;
        return p;
    };

    // Textures and maps of every frame, moved by their flow
    std::vector<std::vector<Image>> frameTerrains(options.frames);
    std::vector<std::vector<MapLayer>> frameMaps(options.frames);
    for (int f = 0; f < options.frames; ++f) {
        for (int t = 0; t < n; ++t) {
            int dx = 0, dy = 0;
            if (t < (int)options.flow.size()) {
                dx = (int)std::lround(options.flow[t][0] * width * f / options.frames);
                dy = (int)std::lround(options.flow[t][1] * height * f / options.frames);
            }
            frameTerrains[f].push_back(shiftImage(terrains[t], dx, dy));
            for (size_t m = 0; m < maps.size(); ++m) {
                if (t == 0)
                    frameMaps[f].push_back({maps[m].name, maps[m].kind, {}});
                frameMaps[f][m].images.push_back(shiftImage(maps[m].images[t], dx, dy));
            }
        }
    }

    // Guides for seams that follow the textures: per frame and seam, the heights of the
    // terrains on both sides (moved with their flow), scaled to 0..1
    std::vector<std::vector<SeamGuide>> guides;
    if (options.follow > 0.0) {
        guides.resize(options.frames);
        for (int f = 0; f < options.frames; ++f) {
            for (int t = 1; t < n; ++t) {
                SeamGuide guide;
                guide.width = width;
                guide.height = height;
                guide.strength = options.follow;
                guide.cost.resize((size_t)width * height);
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < width; ++x) {
                        auto heightAt = [&](int terrain) {
                            int dx = 0, dy = 0;
                            if (terrain < (int)options.flow.size()) {
                                dx = (int)std::lround(options.flow[terrain][0] * width * f / options.frames);
                                dy = (int)std::lround(options.flow[terrain][1] * height * f / options.frames);
                            }
                            const HeightMap& map = heights[terrain];
                            return map.at(((x - dx) % width + width) % width, ((y - dy) % height + height) % height);
                        };
                        guide.cost[(size_t)y * width + x] = heightAt(t) + heightAt(t - 1);
                    }
                }
                const auto [low, high] = std::minmax_element(guide.cost.begin(), guide.cost.end());
                const float lo = *low, span = std::max(*high - *low, 1e-6f);
                for (float& c : guide.cost)
                    c = (c - lo) / span;
                guides[f].push_back(std::move(guide));
            }
        }
    }

    // Ids
    if (options.kind == TileKind::Corner) {
        set.ids = cornerIds(n, options.crossings);
        set.slot_.assign((size_t)power(n, 4) * power(options.crossings, 4), -1);
    } else {
        for (int layer = 0; layer < (set.layered ? n - 1 : 1); ++layer)
            for (int mask : options.kind == TileKind::Path ? pathTiles() : blobTiles())
                set.ids.push_back(layer * BLOB_LAYER_STRIDE + mask);
        set.ids.push_back(BLOB_EMPTY);
        set.slot_.assign((size_t)std::max(n - 1, 1) * BLOB_LAYER_STRIDE, -1);
    }
    for (size_t i = 0; i < set.ids.size(); ++i)
        set.slot_[set.ids[i]] = (int)i;
    for (const auto& entry : options.tileSeeds)
        if (entry.first < 0 || entry.first >= (int)set.slot_.size() || set.slot_[entry.first] < 0)
            throw std::invalid_argument("No tile " + std::to_string(entry.first) + " in this tile set for a tile seed");

    // Blob tiles are assembled from quarter tiles, generated first for every layer, variant and frame
    const int seamLayers = options.kind != TileKind::Corner ? (set.layered ? n - 1 : 1) : n - 1;
    std::vector<Gradient> quarters; // [((layer * variants + variant) * frames + frame) * 16 + mask]
    auto quarterAt = [&](int layer, int variant, int frame) {
        return quarters.begin() + (((size_t)layer * options.variants + variant) * options.frames + frame) * TILE_COUNT;
    };
    if (options.kind != TileKind::Corner) {
        if (width % 2 != 0 || height % 2 != 0)
            throw std::invalid_argument(std::string(options.kind == TileKind::Path ? "Path" : "Blob") +
                                        " tile sets need an even tile width and height");
        GradientParams quarter = quarterParams(params);
        try {
            validateParams(quarter);
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument(std::string("Blob and path tiles are built from quarter tiles, where lengths "
                                                    "count twice (as fractions of the quarter): ") + e.what());
        }
        const int count = seamLayers * options.variants * options.frames * TILE_COUNT;
        quarters.resize(count);
        parallelFor(count, [&](int i) {
            const int mask = i % TILE_COUNT, frame = i / TILE_COUNT % options.frames;
            const int variant = i / TILE_COUNT / options.frames % options.variants;
            const int layer = i / TILE_COUNT / options.frames / options.variants;
            std::mt19937_64 rng = layer == 0 ? tileVariantRng(options.seed, mask, variant)
                                             : layerRng(options.seed, mask, variant, layer);
            // Quarter tiles are half as long, so the tide moves their crossings twice as far
            const double seam = quarter.seam + 2.0 * (crossingAt(0, frame) - params.seam);
            quarters[i] = generateGradient(uniformTile((unsigned)mask, seam), frameParams(quarter, frame), rng);
        });
    }

    const bool original = n == 2 && options.crossings == 1;
    const int perBlock = (int)set.ids.size();
    const int total = perBlock * options.variants * options.frames;
    set.weights_.resize(total);
    set.layers_.assign(1 + maps.size(), std::vector<Image>(total));
    parallelFor(total, [&](int i) {
        const int id = set.ids[i % perBlock];
        const int block = i / perBlock, variant = block % options.variants, frame = block / options.variants;
        const std::vector<Image>& textures = frameTerrains[frame];
        const std::vector<MapLayer>& layerMaps = frameMaps[frame];
        std::vector<Gradient>& seams = set.weights_[i];

        if (options.kind == TileKind::Corner) {
            const CornerTile tile = set.cornerTile(id);
            seams.resize(n - 1);
            for (int t = 1; t < n; ++t) {
                TileSpec spec;
                for (int c = 0; c < 4; ++c)
                    if (tile.corners[c] >= t)
                        spec.mask |= CORNER_BITS[c];
                for (int e = 0; e < 4; ++e)
                    spec.crossings[e] = crossingAt(tile.edges[e], frame);
                std::mt19937_64 rng = original ? tileVariantRng(seedOf(id), id, variant)
                                               : layerRng(seedOf(id), id, variant, t);
                seams[t - 1] = generateGradient(spec, frameParams(params, frame), rng,
                                                guides.empty() ? nullptr : &guides[frame][t - 1]);
                // Plain tiles of terrain p get patches of the terrain below (or above, for the lowest)
                const int p = tile.corners[0];
                const bool plainTile = p == tile.corners[1] && p == tile.corners[2] && p == tile.corners[3];
                if (plainTile && variant > 0 && options.patches > 0 && (p > 0 ? t == p : t == 1)) {
                    std::mt19937_64 patchRng = layerRng(seedOf(id), id, variant, PATCH_SALT);
                    addPatches(seams[t - 1], params, options.patches, options.patchSize, p > 0, patchRng);
                }
                shapeWeights(seams[t - 1], &heights[t], &heights[t - 1], options.weights);
            }
            std::vector<const Image*> stack;
            std::vector<const Gradient*> seamPointers;
            for (int t = 0; t < n; ++t) {
                stack.push_back(&textures[t]);
                if (t > 0)
                    seamPointers.push_back(&seams[t - 1]);
            }
            set.layers_[0][i] = blendStack(stack, seamPointers, MapKind::Color, options.colorSpace);
            if (decorate.any()) {
                std::vector<const Image*> raised(stack.begin() + 1, stack.end());
                decorateTile(set.layers_[0][i], seamPointers, raised, decorate);
            }
            for (size_t m = 0; m < layerMaps.size(); ++m) {
                std::vector<const Image*> mapStack;
                for (const Image& image : layerMaps[m].images)
                    mapStack.push_back(&image);
                set.layers_[m + 1][i] = blendStack(mapStack, seamPointers, layerMaps[m].kind, options.colorSpace);
            }
            return;
        }

        // Blob and path tiles: a seam of terrain `above` over terrain `below` (transparent when layered)
        const int layer = id == BLOB_EMPTY ? 0 : id / BLOB_LAYER_STRIDE;
        const int mask = id == BLOB_EMPTY ? BLOB_EMPTY : id % BLOB_LAYER_STRIDE;
        const int above = layer + 1;
        seams.resize(1);
        seams[0] = blobGradient(mask, &*quarterAt(layer, variant, frame), width, height);
        const bool plainTop = mask == 255, plainBottom = mask == BLOB_EMPTY && !set.layered;
        if ((plainTop || plainBottom) && variant > 0 && options.patches > 0) {
            std::mt19937_64 patchRng = layerRng(options.seed, id, variant, PATCH_SALT);
            addPatches(seams[0], params, options.patches, options.patchSize, plainTop, patchRng);
        }
        shapeWeights(seams[0], &heights[above], &heights[above - 1], options.weights);
        if (set.layered && id == BLOB_EMPTY) {
            set.layers_[0][i] = textures[0];
            for (size_t m = 0; m < layerMaps.size(); ++m)
                set.layers_[m + 1][i] = layerMaps[m].images[0];
            return;
        }
        auto below = [&](const Image& lower) {
            return set.layered ? Image(lower.width, lower.height, lower.channels, lower.depth) : lower;
        };
        set.layers_[0][i] = blendTile(textures[above], below(textures[above - 1]), seams[0], options.colorSpace);
        if (decorate.any())
            decorateTile(set.layers_[0][i], {&seams[0]}, {&textures[above]}, decorate);
        for (size_t m = 0; m < layerMaps.size(); ++m) {
            const MapLayer& map = layerMaps[m];
            set.layers_[m + 1][i] = blendImages(map.images[above], below(map.images[above - 1]), seams[0], map.kind,
                                                options.colorSpace);
        }
    });

    // Isometric tiles: every finished image becomes a diamond
    if (options.isometric) {
        const int isoWidth = options.isoWidth > 0 ? options.isoWidth : width / 4 * 4;
        if (isoWidth < 4)
            throw std::invalid_argument("Tiles are too small for isometric tiles");
        for (std::vector<Image>& layer : set.layers_)
            parallelFor((int)layer.size(), [&](int i) { layer[i] = isometricImage(layer[i], 1, 1, isoWidth); });
        set.isometric = true;
        set.squareSize = width;
        set.tileWidth = isoWidth;
        set.tileHeight = isoWidth / 2;
        set.channels = set.layers_[0][0].channels;
    }
    return set;
}


TileSet generateTileSet(const Image& top, const Image& bottom, const TileSetOptions& options) {
    TileSetInputs inputs;
    inputs.terrains = {bottom, top};
    return generateTileSet(inputs, options);
}


namespace {

// Tile names refer to where the tile sits around an island of top texture
const std::vector<LayoutCell> LEGACY_CELLS = {
    {0, 0, CORNER_BR},             // NW outer corner
    {1, 0, CORNER_BL | CORNER_BR}, // N edge
    {2, 0, CORNER_BL},             // NE outer corner
    {3, 0, 15 & ~CORNER_BR},       // NW inner corner
    {4, 0, 15 & ~CORNER_BL},       // NE inner corner
    {0, 1, CORNER_TR | CORNER_BR}, // W edge
    {1, 1, 15},                    // top texture
    {2, 1, CORNER_TL | CORNER_BL}, // E edge
    {3, 1, 15 & ~CORNER_TR},       // SW inner corner
    {4, 1, 15 & ~CORNER_TL},       // SE inner corner
    {0, 2, CORNER_TR},             // SW outer corner
    {1, 2, CORNER_TL | CORNER_TR}, // S edge
    {2, 2, CORNER_TL},             // SE outer corner
    {3, 2, 0},                     // bottom texture
};

/** Tiles in rows of `columns`, starting at cell `first` */
void addRows(std::vector<LayoutCell>& cells, const std::vector<int>& ids, int columns, int first = 0, int offset = 0) {
    for (size_t i = 0; i < ids.size(); ++i) {
        int cell = first + (int)i;
        cells.push_back({cell % columns, cell / columns, ids[i] + offset});
    }
}


/** GameMaker's 16-tile template: slot s has dark (bottom texture) corners s, so tile 15 - s */
std::vector<int> gameMaker16Tiles() {
    std::vector<int> ids;
    for (int slot = 0; slot < TILE_COUNT; ++slot)
        ids.push_back(15 - slot);
    return ids;
}

/** The blob tiles of a rectangular island of top texture, size columns x rows, at (x, y) */
std::vector<LayoutCell> island(int columns, int rows, int x, int y) {
    std::vector<LayoutCell> cells;
    auto inside = [&](int c, int r) { return c >= 0 && r >= 0 && c < columns && r < rows; };
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < columns; ++c) {
            int id = (inside(c, r - 1) ? BLOB_N : 0) | (inside(c + 1, r - 1) ? BLOB_NE : 0) |
                     (inside(c + 1, r) ? BLOB_E : 0) | (inside(c + 1, r + 1) ? BLOB_SE : 0) |
                     (inside(c, r + 1) ? BLOB_S : 0) | (inside(c - 1, r + 1) ? BLOB_SW : 0) |
                     (inside(c - 1, r) ? BLOB_W : 0) | (inside(c - 1, r - 1) ? BLOB_NW : 0);
            cells.push_back({x + c, y + r, reduceBlobMask(id)});
        }
    }
    return cells;
}


/** A cell surrounded on all four sides but on no diagonal: every quarter is an inner corner */
constexpr int INNER_CORNERS = BLOB_N | BLOB_E | BLOB_S | BLOB_W;

} // namespace


const std::vector<LayoutInfo>& layouts() {
    //  layout, name, kind, variants, frames, terrains, crossings
    static const std::vector<LayoutInfo> all = {
        {Layout::Dual, "dual", TileKind::Corner, true, true, true, true},
        {Layout::Legacy, "legacy", TileKind::Corner, false, false, false, false},
        {Layout::Blob, "blob", TileKind::Blob, true, true, true, false},
        {Layout::GameMaker, "gamemaker", TileKind::Blob, false, true, true, false},
        {Layout::GameMaker16, "gamemaker16", TileKind::Corner, false, true, false, false},
        {Layout::RpgMaker, "rpgmaker", TileKind::Blob, false, false, false, false},
        {Layout::RpgMakerXp, "rpgmaker-xp", TileKind::Blob, false, false, false, false},
        {Layout::Paths, "paths", TileKind::Path, true, true, true, false},
    };
    return all;
}


const char* tileKindName(TileKind kind) {
    switch (kind) {
    case TileKind::Corner:
        return "corner";
    case TileKind::Blob:
        return "blob";
    case TileKind::Path:
        return "path";
    }
    return "?";
}


const LayoutInfo& layoutInfo(Layout layout) {
    for (const LayoutInfo& info : layouts())
        if (info.layout == layout)
            return info;
    throw std::logic_error("layoutInfo: unknown layout");
}


std::optional<Layout> findLayout(const std::string& name) {
    for (const LayoutInfo& info : layouts())
        if (name == info.name)
            return info.layout;
    return std::nullopt;
}


LayoutBlock layoutBlock(const TileSet& set, Layout layout) {
    const LayoutInfo& info = layoutInfo(layout);
    const std::string name = info.name;
    if (info.kind != set.kind)
        throw std::invalid_argument("The " + name + " layout needs " + tileKindName(info.kind) + " tiles");
    if (set.variants > 1 && !info.variants)
        throw std::invalid_argument("The " + name + " layout cannot hold several variants");
    if (set.frames > 1 && !info.frames)
        throw std::invalid_argument("The " + name + " layout cannot hold animation frames");
    if (set.terrains > 2 && !info.terrains)
        throw std::invalid_argument("The " + name + " layout holds two terrains only");
    if (set.crossings > 1 && !info.crossings)
        throw std::invalid_argument("The " + name + " layout cannot hold several crossings per edge");

    LayoutBlock block;
    std::vector<LayoutCell>& cells = block.cells;
    const int n = set.terrains;
    switch (layout) {
    case Layout::Dual:
        if (set.crossings == 1) {
            block.columns = block.rows = n * n;
            for (int id : set.ids)
                cells.push_back({id % (n * n), id / (n * n), id});
        } else {
            block.columns = n * n * set.crossings;
            addRows(cells, set.ids, block.columns);
        }
        break;
    case Layout::Legacy:
        block.columns = 5;
        block.rows = 3;
        cells = LEGACY_CELLS;
        break;
    case Layout::Blob:
    case Layout::GameMaker: {
        const bool gameMaker = layout == Layout::GameMaker;
        block.columns = 8;
        if (!set.layered) {
            block.rows = 6;
            addRows(cells, blobTiles(), 8, gameMaker ? 1 : 0);
            if (!gameMaker)
                cells.push_back({47 % 8, 47 / 8, BLOB_EMPTY});
            break;
        }
        // The plain lowest terrain first (after GameMaker's empty tile), then a block per terrain
        block.rows = 1 + 6 * (n - 1);
        cells.push_back({gameMaker ? 1 : 0, 0, BLOB_EMPTY});
        for (int layer = 0; layer < n - 1; ++layer)
            addRows(cells, blobTiles(), 8, 8 + 48 * layer, layer * BLOB_LAYER_STRIDE);
        break;
    }
    case Layout::GameMaker16:
        block.columns = 8;
        block.rows = 3;
        addRows(cells, gameMaker16Tiles(), 8, 1);
        break;
    case Layout::RpgMaker:
        block.columns = 2;
        block.rows = 3;
        cells = {{0, 0, 0}, {1, 0, INNER_CORNERS}};
        for (const LayoutCell& c : island(2, 2, 0, 1))
            cells.push_back(c);
        break;
    case Layout::Paths:
        block.columns = 4;
        block.rows = 1 + 4 * (set.layered ? n - 1 : 1);
        cells.push_back({0, 0, BLOB_EMPTY});
        for (int layer = 0; layer < (set.layered ? n - 1 : 1); ++layer)
            for (int sides = 0; sides < 16; ++sides)
                cells.push_back({sides % 4, 1 + 4 * layer + sides / 4, pathTiles()[sides] + layer * BLOB_LAYER_STRIDE});
        break;
    case Layout::RpgMakerXp:
        block.columns = 3;
        block.rows = 4;
        cells = {{0, 0, 0}, {2, 0, INNER_CORNERS}};
        for (const LayoutCell& c : island(3, 3, 0, 1))
            cells.push_back(c);
        break;
    }
    if (block.rows == 0)
        block.rows = cells.empty() ? 1 : cells.back().row + 1;
    return block;
}


std::vector<SheetCell> sheetCells(const TileSet& set, Layout layout) {
    const LayoutBlock block = layoutBlock(set, layout);
    std::vector<SheetCell> cells;
    for (int frame = 0; frame < set.frames; ++frame) {
        for (int variant = 0; variant < set.variants; ++variant) {
            const int b = frame * set.variants + variant;
            for (size_t i = 0; i < block.cells.size(); ++i) {
                const LayoutCell& c = block.cells[i];
                cells.push_back({c.column + b * block.columns, c.row, b * (int)block.cells.size() + (int)i, c.id,
                                 variant, frame});
            }
        }
    }
    return cells;
}


void sheetSize(const TileSet& set, Layout layout, int& columns, int& rows) {
    const LayoutBlock block = layoutBlock(set, layout);
    columns = block.columns * set.variants * set.frames;
    rows = block.rows;
}


Image composeSheet(const TileSet& set, Layout layout, int layer, int padding) {
    if (padding < 0)
        throw std::invalid_argument("padding must not be negative");
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    int columns, rows;
    sheetSize(set, layout, columns, rows);
    const int w = set.tileWidth, h = set.tileHeight, p = padding;
    const int strideX = w + 2 * p, strideY = h + 2 * p;
    Image sheet;
    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        Image tile = set.layerImage(cell.id, cell.variant, layer, cell.frame);
        if (sheet.empty())
            sheet = Image(strideX * columns, strideY * rows, tile.channels, tile.depth);
        const int x0 = cell.column * strideX + p, y0 = cell.row * strideY + p;
        sheet.blit(tile, x0, y0);
        // Repeat the edge pixels into the padding, corners included
        const size_t bytes = tile.bytesPerPixel();
        for (int y = -p; y < h + p; ++y) {
            const int sy = std::clamp(y, 0, h - 1);
            for (int x = -p; x < w + p; ++x) {
                if (x >= 0 && x < w && y >= 0 && y < h)
                    continue;
                std::copy_n(tile.at(std::clamp(x, 0, w - 1), sy), bytes, sheet.at(x0 + x, y0 + y));
            }
        }
    }
    return sheet;
}


uint32_t positionHash(int64_t column, int64_t row, uint32_t salt) {
    uint64_t v = (uint64_t)column * 0x9E3779B97F4A7C15ull ^ ((uint64_t)row + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full;
    v ^= (uint64_t)salt * 0xD6E8FEB86659FD93ull;
    v ^= v >> 31;
    v *= 0xBF58476D1CE4E5B9ull;
    v ^= v >> 29;
    return (uint32_t)v;
}


namespace {

/** Draws src over dst at (x, y), using src's alpha */
void blitOver(Image& dst, const Image& src, int x0, int y0) {
    const bool alpha = src.channels == 2 || src.channels == 4;
    if (!alpha) {
        dst.blit(src, x0, y0);
        return;
    }
    const int color = src.channels - 1;
    const double max = src.maxValue();
    for (int y = 0; y < src.height; ++y) {
        for (int x = 0; x < src.width; ++x) {
            const double a = src.sample(x, y, color) / max;
            if (a <= 0.0)
                continue;
            for (int c = 0; c < src.channels; ++c) {
                double over = c == color ? a + dst.sample(x0 + x, y0 + y, c) / max * (1.0 - a)
                                         : (src.sample(x, y, c) * a + dst.sample(x0 + x, y0 + y, c) * (1.0 - a)) / max;
                dst.setSample(x0 + x, y0 + y, c, (unsigned)std::lround(std::clamp(over, 0.0, 1.0) * max));
            }
        }
    }
}

} // namespace


MapTiles mapTiles(const TileSet& set, const std::vector<std::string>& grid) {
    if (grid.size() < 2 || grid[0].size() < 2)
        throw std::invalid_argument("renderMap: the grid must be at least 2x2");
    for (const std::string& row : grid) {
        if (row.size() != grid[0].size())
            throw std::invalid_argument("renderMap: grid rows must all be the same length");
    }
    auto terrainAt = [&](size_t column, size_t row) {
        char c = grid[row][column];
        int terrain = c == '.' || c == ' ' ? 0 : (c >= '0' && c <= '9') ? c - '0' : 1;
        if (terrain >= set.terrains)
            throw std::invalid_argument(std::string("renderMap: no terrain ") + c + " in this tile set");
        return terrain;
    };
    auto variantAt = [&](size_t column, size_t row) {
        return (int)(positionHash((int64_t)column, (int64_t)row) % (uint32_t)set.variants);
    };

    MapTiles out;
    if (set.kind != TileKind::Corner) {
        const bool paths = set.kind == TileKind::Path;
        const long columns = (long)grid[0].size(), rows = (long)grid.size();
        out.columns = (int)columns;
        out.rows = (int)rows;
        const int layers = set.layered ? set.terrains - 1 : 1;
        out.layers.assign(set.layered ? layers + 1 : 1, std::vector<MapTile>((size_t)(columns * rows)));
        for (int layer = 0; layer < layers; ++layer) {
            auto topAt = [&](long column, long row) {
                return column >= 0 && row >= 0 && column < columns && row < rows &&
                       terrainAt((size_t)column, (size_t)row) > layer;
            };
            for (long row = 0; row < rows; ++row) {
                for (long column = 0; column < columns; ++column) {
                    const int variant = variantAt((size_t)column, (size_t)row);
                    const size_t at = (size_t)(row * columns + column);
                    if (set.layered && layer == 0)
                        out.layers[0][at] = {BLOB_EMPTY, variant};
                    int id = BLOB_EMPTY;
                    if (topAt(column, row)) {
                        id = (topAt(column, row - 1) ? BLOB_N : 0) | (topAt(column + 1, row - 1) ? BLOB_NE : 0) |
                             (topAt(column + 1, row) ? BLOB_E : 0) | (topAt(column + 1, row + 1) ? BLOB_SE : 0) |
                             (topAt(column, row + 1) ? BLOB_S : 0) | (topAt(column - 1, row + 1) ? BLOB_SW : 0) |
                             (topAt(column - 1, row) ? BLOB_W : 0) | (topAt(column - 1, row - 1) ? BLOB_NW : 0);
                        id = (paths ? id & (BLOB_N | BLOB_E | BLOB_S | BLOB_W) : reduceBlobMask(id)) +
                             layer * BLOB_LAYER_STRIDE;
                    } else if (set.layered) {
                        continue;
                    }
                    out.layers[set.layered ? layer + 1 : 0][at] = {id, variant};
                }
            }
        }
        return out;
    }

    const size_t columns = grid[0].size() - 1, rows = grid.size() - 1;
    out.columns = (int)columns;
    out.rows = (int)rows;
    out.layers.assign(1, std::vector<MapTile>(columns * rows));
    auto crossing = [&](int64_t column, int64_t row, uint32_t orientation) {
        return set.crossings > 1 ? (int)(positionHash(column, row, orientation) % (uint32_t)set.crossings) : 0;
    };
    for (size_t row = 0; row < rows; ++row) {
        for (size_t column = 0; column < columns; ++column) {
            CornerTile tile;
            tile.corners[0] = terrainAt(column, row);
            tile.corners[1] = terrainAt(column + 1, row);
            tile.corners[2] = terrainAt(column, row + 1);
            tile.corners[3] = terrainAt(column + 1, row + 1);
            // Horizontal edges are named by their left point, vertical edges by their top point
            const int64_t c = (int64_t)column, r = (int64_t)row;
            const int choices[4] = {crossing(c, r, 1), crossing(c + 1, r, 2), crossing(c, r + 1, 1), crossing(c, r, 2)};
            for (int e = 0; e < 4; ++e)
                tile.edges[e] = tile.corners[EDGE_ENDS[e][0]] != tile.corners[EDGE_ENDS[e][1]] ? choices[e] : 0;
            out.layers[0][row * columns + column] = {set.cornerId(tile), variantAt(column, row)};
        }
    }
    return out;
}


Image renderMap(const TileSet& set, const std::vector<std::string>& grid, int frame) {
    const MapTiles tiles = mapTiles(set, grid);
    const int w = set.tileWidth, h = set.tileHeight;
    const long columns = tiles.columns, rows = tiles.rows;
    // A map of columns x rows tiles: side by side, or diamonds on an isometric grid (columns
    // down to the right, rows down to the left), drawn over each other at their transparent edges
    Image map = set.isometric ? Image((int)(columns + rows) * w / 2, (int)(columns + rows) * h / 2, set.channels, set.depth)
                              : Image(w * (int)columns, h * (int)rows, set.channels, set.depth);
    auto place = [&](const MapTile& tile, long column, long row, bool over) {
        const Image& image = set.image(tile.id, tile.variant, frame);
        if (set.isometric)
            blitOver(map, image, (int)((column - row + rows - 1) * w / 2), (int)((column + row) * h / 2));
        else if (over)
            blitOver(map, image, (int)column * w, (int)row * h);
        else
            map.blit(image, (int)column * w, (int)row * h);
    };
    if (!set.layered) {
        for (long row = 0; row < rows; ++row)
            for (long column = 0; column < columns; ++column)
                place(tiles.layers[0][(size_t)(row * columns + column)], column, row, false);
        return map;
    }
    // Layered sets: the plain lowest terrain under the first terrain, cell by cell, then each
    // terrain above over the map
    for (size_t layer = 1; layer < tiles.layers.size(); ++layer) {
        for (long row = 0; row < rows; ++row) {
            for (long column = 0; column < columns; ++column) {
                const size_t at = (size_t)(row * columns + column);
                if (layer == 1)
                    place(tiles.layers[0][at], column, row, false);
                if (tiles.layers[layer][at].id != NO_TILE)
                    place(tiles.layers[layer][at], column, row, true);
            }
        }
    }
    return map;
}


std::vector<std::string> previewGrid(const TileSet& set) {
    static const std::vector<std::string> island = {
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
    // Roads with bends, junctions, a crossroads, a loop and a lone cell
    static const std::vector<std::string> roads = {
        ".............",
        ".XXXXXXX..X..",
        ".X.....X..X..",
        ".X..XXXXXXXX.",
        ".X..X..X.....",
        ".XXXXX.X..X..",
        "....X..XXXX..",
        "....X........",
        ".............",
    };
    if (set.kind == TileKind::Path) {
        if (set.terrains == 2)
            return roads;
        // Roads of each terrain crossing the ones below
        std::vector<std::string> grid = roads;
        for (size_t r = 0; r < grid.size(); ++r)
            for (size_t c = 0; c < grid[r].size(); ++c)
                if (grid[r][c] == 'X')
                    grid[r][c] = (char)('1' + (c / 2 + r) % (set.terrains - 1));
        return grid;
    }
    if (set.terrains == 2)
        return island;
    // Every terrain, in patches that meet each other
    static const std::vector<std::string> patches = {
        "0000000000000",
        "0011100033300",
        "0111110333330",
        "0112211233330",
        "0122222223300",
        "0012222221100",
        "0003322111100",
        "0003333310000",
        "0000000000000",
    };
    std::vector<std::string> grid = patches;
    for (std::string& row : grid)
        for (char& c : row)
            c = (char)('0' + std::min(c - '0', set.terrains - 1));
    return grid;
}


Image renderPreview(const TileSet& set, int frame) {
    return renderMap(set, previewGrid(set), frame);
}

} // namespace ct

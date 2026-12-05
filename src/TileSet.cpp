/**
 * @file TileSet.cpp
 *
 * TileSet implementation file
 */
#include "TileSet.h"

#include <algorithm>
#include <stdexcept>

#include "Parallel.h"

namespace ct {

size_t TileSet::index(int id, int variant) const {
    if (!has(id) || variant < 0 || variant >= variants)
        throw std::out_of_range("TileSet: no tile " + std::to_string(id) + " in variant " + std::to_string(variant));
    return (size_t)variant * ids.size() + (size_t)slot_[id];
}


std::mt19937_64 tileVariantRng(uint64_t seed, int id, int variant) {
    if (variant == 0)
        return tileRng(seed, (unsigned)id);
    std::seed_seq seq{(uint32_t)seed, (uint32_t)(seed >> 32), (uint32_t)id, (uint32_t)variant};
    return std::mt19937_64(seq);
}


Image TileSet::layerImage(int id, int variant, int layer) const {
    if (layer == MASK_LAYER)
        return weightImage(weights(id, variant));
    return image(id, variant, layer);
}


TileSet generateTileSet(const TileSetInputs& inputs, const TileSetOptions& options) {
    const Image& top = inputs.top;
    const Image& bottom = inputs.bottom;
    if (top.width != bottom.width || top.height != bottom.height)
        throw std::invalid_argument("Top and bottom images do not share the same dimensions");
    if (top.channels != bottom.channels || top.depth != bottom.depth)
        throw std::invalid_argument("Top and bottom images must have the same channel count and depth");
    if (options.params.width != top.width || options.params.height != top.height)
        throw std::invalid_argument("Gradient size does not match the images");
    if (options.variants < 1)
        throw std::invalid_argument("A tile set needs at least one variant");
    for (const MapPair& map : inputs.maps) {
        if (map.top.width != top.width || map.top.height != top.height || map.bottom.width != top.width ||
            map.bottom.height != top.height)
            throw std::invalid_argument("The " + map.name + " maps must be the same size as the textures");
        if (map.top.channels != map.bottom.channels || map.top.depth != map.bottom.depth)
            throw std::invalid_argument("The " + map.name + " maps must have the same channel count and depth");
    }

    // Heights for height blending: given, or the textures' brightness
    HeightMap topHeight, bottomHeight;
    if (options.weights.height > 0.0) {
        topHeight = inputs.topHeight.empty() ? heightMap(top) : inputs.topHeight;
        bottomHeight = inputs.bottomHeight.empty() ? heightMap(bottom) : inputs.bottomHeight;
    }

    TileSet set;
    set.kind = options.kind;
    set.variants = options.variants;
    set.tileWidth = top.width;
    set.tileHeight = top.height;
    set.channels = top.channels;
    set.depth = top.depth;
    for (const MapPair& map : inputs.maps)
        set.mapNames.push_back(map.name);
    for (int mask = 0; mask < TILE_COUNT; ++mask)
        set.ids.push_back(mask);
    set.slot_.assign(TILE_COUNT, -1);
    for (size_t i = 0; i < set.ids.size(); ++i)
        set.slot_[set.ids[i]] = (int)i;

    const int perVariant = (int)set.ids.size();
    const int total = perVariant * options.variants;
    set.weights_.resize(total);
    set.layers_.assign(1 + inputs.maps.size(), std::vector<Image>(total));
    parallelFor(total, [&](int i) {
        const int variant = i / perVariant, id = set.ids[i % perVariant];
        std::mt19937_64 rng = tileVariantRng(options.seed, id, variant);
        Gradient& weights = set.weights_[i];
        weights = generateGradient((unsigned)id, options.params, rng);
        shapeWeights(weights, &topHeight, &bottomHeight, options.weights);
        set.layers_[0][i] = blendTile(top, bottom, weights, options.colorSpace);
        for (size_t m = 0; m < inputs.maps.size(); ++m) {
            const MapPair& map = inputs.maps[m];
            set.layers_[m + 1][i] = blendImages(map.top, map.bottom, weights, map.kind, options.colorSpace);
        }
    });
    return set;
}


TileSet generateTileSet(const Image& top, const Image& bottom, const TileSetOptions& options) {
    TileSetInputs inputs;
    inputs.top = top;
    inputs.bottom = bottom;
    return generateTileSet(inputs, options);
}


namespace {

std::vector<LayoutCell> dualCells() {
    std::vector<LayoutCell> cells;
    for (int mask = 0; mask < TILE_COUNT; ++mask)
        cells.push_back({mask % 4, mask / 4, mask});
    return cells;
}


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

} // namespace


const std::vector<LayoutInfo>& layouts() {
    static const std::vector<LayoutInfo> all = {
        {Layout::Dual, "dual", TileKind::Corner, 4, 4, true, dualCells()},
        {Layout::Legacy, "legacy", TileKind::Corner, 5, 3, false, LEGACY_CELLS},
    };
    return all;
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


std::vector<SheetCell> sheetCells(const TileSet& set, Layout layout) {
    const LayoutInfo& info = layoutInfo(layout);
    if (info.kind != set.kind)
        throw std::invalid_argument(std::string("The ") + info.name + " layout needs a different kind of tile set");
    if (set.variants > 1 && !info.variants)
        throw std::invalid_argument(std::string("The ") + info.name + " layout cannot hold several variants");

    std::vector<SheetCell> cells;
    for (int variant = 0; variant < set.variants; ++variant) {
        for (size_t i = 0; i < info.cells.size(); ++i) {
            const LayoutCell& c = info.cells[i];
            cells.push_back({c.column + variant * info.columns, c.row,
                             variant * (int)info.cells.size() + (int)i, c.id, variant});
        }
    }
    return cells;
}


Image composeSheet(const TileSet& set, Layout layout, int layer) {
    const LayoutInfo& info = layoutInfo(layout);
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const int w = set.tileWidth, h = set.tileHeight;
    Image sheet;
    for (const SheetCell& cell : cells) {
        if (cell.id == NO_TILE)
            continue;
        Image tile = set.layerImage(cell.id, cell.variant, layer);
        if (sheet.empty())
            sheet = Image(w * info.columns * set.variants, h * info.rows, tile.channels, tile.depth);
        sheet.blit(tile, cell.column * w, cell.row * h);
    }
    return sheet;
}


namespace {

/** A well-mixed hash of a map position, for picking variants */
uint32_t positionHash(size_t column, size_t row) {
    uint64_t v = column * 0x9E3779B97F4A7C15ull ^ (row + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full;
    v ^= v >> 31;
    v *= 0xBF58476D1CE4E5B9ull;
    v ^= v >> 29;
    return (uint32_t)v;
}

} // namespace


Image renderMap(const TileSet& set, const std::vector<std::string>& grid) {
    if (grid.size() < 2 || grid[0].size() < 2)
        throw std::invalid_argument("renderMap: the grid must be at least 2x2");
    for (const std::string& row : grid) {
        if (row.size() != grid[0].size())
            throw std::invalid_argument("renderMap: grid rows must all be the same length");
    }
    auto isTop = [&](size_t column, size_t row) {
        char c = grid[row][column];
        return c != '.' && c != ' ';
    };

    const int w = set.tileWidth, h = set.tileHeight;
    const size_t columns = grid[0].size() - 1, rows = grid.size() - 1;
    Image map(w * (int)columns, h * (int)rows, set.channels, set.depth);
    for (size_t row = 0; row < rows; ++row) {
        for (size_t column = 0; column < columns; ++column) {
            int mask = (isTop(column, row) ? (int)CORNER_TL : 0) | (isTop(column + 1, row) ? (int)CORNER_TR : 0) |
                       (isTop(column, row + 1) ? (int)CORNER_BL : 0) | (isTop(column + 1, row + 1) ? (int)CORNER_BR : 0);
            int variant = (int)(positionHash(column, row) % (uint32_t)set.variants);
            map.blit(set.image(mask, variant), (int)column * w, (int)row * h);
        }
    }
    return map;
}


Image renderPreview(const TileSet& set) {
    static const std::vector<std::string> grid = {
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
    return renderMap(set, grid);
}

} // namespace ct

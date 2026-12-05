/**
 * @file TileSet.cpp
 *
 * TileSet implementation file
 */
#include "TileSet.h"

#include <algorithm>
#include <array>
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


GradientParams quarterParams(const GradientParams& params) {
    GradientParams quarter = params;
    quarter.width = params.width / 2;
    quarter.height = params.height / 2;
    quarter.blend = params.blend * 2.0;
    quarter.roughness = params.roughness * 2.0;
    quarter.scale = params.scale * 2.0;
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


/** The weights of a blob tile, from the quarter tiles of one variant (indexed by corner mask) */
Gradient blobGradient(int id, const std::vector<Gradient>& quarters, int width, int height) {
    Gradient g;
    g.width = width;
    g.height = height;
    if (id == BLOB_EMPTY) {
        g.weights.assign((size_t)width * height, 1.0f);
        return g;
    }
    g.weights.resize((size_t)width * height);
    const std::array<int, 4> masks = blobQuarters(id);
    const int hw = width / 2, hh = height / 2;
    for (int q = 0; q < 4; ++q) {
        const Gradient& part = quarters[masks[q]];
        const int ox = (q % 2) * hw, oy = (q / 2) * hh;
        for (int y = 0; y < hh; ++y)
            std::copy_n(part.weights.begin() + (size_t)y * hw, hw, g.weights.begin() + (size_t)(oy + y) * width + ox);
    }
    return g;
}

} // namespace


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
    if (options.kind == TileKind::Corner) {
        for (int mask = 0; mask < TILE_COUNT; ++mask)
            set.ids.push_back(mask);
    } else {
        set.ids = blobTiles();
        set.ids.push_back(BLOB_EMPTY);
    }
    set.slot_.assign(options.kind == TileKind::Corner ? TILE_COUNT : BLOB_EMPTY + 1, -1);
    for (size_t i = 0; i < set.ids.size(); ++i)
        set.slot_[set.ids[i]] = (int)i;

    // Blob tiles are assembled from quarter tiles, generated first for every variant
    std::vector<std::vector<Gradient>> quarters;
    if (options.kind == TileKind::Blob) {
        if (top.width % 2 != 0 || top.height % 2 != 0)
            throw std::invalid_argument("Blob tile sets need an even tile width and height");
        GradientParams quarter = quarterParams(options.params);
        validateParams(quarter);
        quarters.assign(options.variants, std::vector<Gradient>(TILE_COUNT));
        parallelFor(options.variants * TILE_COUNT, [&](int i) {
            const int variant = i / TILE_COUNT, mask = i % TILE_COUNT;
            std::mt19937_64 rng = tileVariantRng(options.seed, mask, variant);
            quarters[variant][mask] = generateGradient((unsigned)mask, quarter, rng);
        });
    }

    const int perVariant = (int)set.ids.size();
    const int total = perVariant * options.variants;
    set.weights_.resize(total);
    set.layers_.assign(1 + inputs.maps.size(), std::vector<Image>(total));
    parallelFor(total, [&](int i) {
        const int variant = i / perVariant, id = set.ids[i % perVariant];
        Gradient& weights = set.weights_[i];
        if (options.kind == TileKind::Corner) {
            std::mt19937_64 rng = tileVariantRng(options.seed, id, variant);
            weights = generateGradient((unsigned)id, options.params, rng);
        } else {
            weights = blobGradient(id, quarters[variant], top.width, top.height);
        }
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

/** Tiles in a row of `columns`, starting at cell `first` */
std::vector<LayoutCell> rowsOf(const std::vector<int>& ids, int columns, int first = 0) {
    std::vector<LayoutCell> cells;
    for (size_t i = 0; i < ids.size(); ++i) {
        int cell = first + (int)i;
        cells.push_back({cell % columns, cell / columns, ids[i]});
    }
    return cells;
}


std::vector<int> blobWithEmpty() {
    std::vector<int> ids = blobTiles();
    ids.push_back(BLOB_EMPTY);
    return ids;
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


std::vector<LayoutCell> rpgMakerCells() {
    std::vector<LayoutCell> cells = {{0, 0, 0}, {1, 0, INNER_CORNERS}};
    for (const LayoutCell& c : island(2, 2, 0, 1))
        cells.push_back(c);
    return cells;
}


std::vector<LayoutCell> rpgMakerXpCells() {
    std::vector<LayoutCell> cells = {{0, 0, 0}, {2, 0, INNER_CORNERS}};
    for (const LayoutCell& c : island(3, 3, 0, 1))
        cells.push_back(c);
    return cells;
}

} // namespace


const std::vector<LayoutInfo>& layouts() {
    static const std::vector<LayoutInfo> all = {
        {Layout::Dual, "dual", TileKind::Corner, 4, 4, true, dualCells()},
        {Layout::Legacy, "legacy", TileKind::Corner, 5, 3, false, LEGACY_CELLS},
        {Layout::Blob, "blob", TileKind::Blob, 8, 6, true, rowsOf(blobWithEmpty(), 8)},
        {Layout::GameMaker, "gamemaker", TileKind::Blob, 8, 6, false, rowsOf(blobTiles(), 8, 1)},
        {Layout::GameMaker16, "gamemaker16", TileKind::Corner, 8, 3, false, rowsOf(gameMaker16Tiles(), 8, 1)},
        {Layout::RpgMaker, "rpgmaker", TileKind::Blob, 2, 3, false, rpgMakerCells()},
        {Layout::RpgMakerXp, "rpgmaker-xp", TileKind::Blob, 3, 4, false, rpgMakerXpCells()},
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
    if (set.kind == TileKind::Blob) {
        const long columns = (long)grid[0].size(), rows = (long)grid.size();
        auto topAt = [&](long column, long row) {
            return column >= 0 && row >= 0 && column < columns && row < rows && isTop((size_t)column, (size_t)row);
        };
        Image map(w * (int)columns, h * (int)rows, set.channels, set.depth);
        for (long row = 0; row < rows; ++row) {
            for (long column = 0; column < columns; ++column) {
                int id = BLOB_EMPTY;
                if (topAt(column, row)) {
                    id = (topAt(column, row - 1) ? BLOB_N : 0) | (topAt(column + 1, row - 1) ? BLOB_NE : 0) |
                         (topAt(column + 1, row) ? BLOB_E : 0) | (topAt(column + 1, row + 1) ? BLOB_SE : 0) |
                         (topAt(column, row + 1) ? BLOB_S : 0) | (topAt(column - 1, row + 1) ? BLOB_SW : 0) |
                         (topAt(column - 1, row) ? BLOB_W : 0) | (topAt(column - 1, row - 1) ? BLOB_NW : 0);
                    id = reduceBlobMask(id);
                }
                int variant = (int)(positionHash((size_t)column, (size_t)row) % (uint32_t)set.variants);
                map.blit(set.image(id, variant), (int)column * w, (int)row * h);
            }
        }
        return map;
    }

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

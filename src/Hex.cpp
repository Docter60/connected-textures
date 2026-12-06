#include "Hex.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>

#include "ExportDetail.h"
#include "Level.h"
#include "TileSet.h"

namespace ct {

using namespace detail;

namespace {

constexpr double SQRT3 = 1.7320508075688772;
constexpr double PI = 3.14159265358979323846;
constexpr double ROUNDING = 0.06; // how round the seams' corners are, in hexagon radii

// Neighbour offsets (column, row) by side, for even and odd rows (odd rows lie half a tile right)
const int EVEN[6][2] = {{1, 0}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}};
const int ODD[6][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 0}, {0, -1}, {1, -1}};

const char* const GODOT_SIDES[6] = {"right_side", "bottom_right_side", "bottom_left_side",
                                    "left_side", "top_left_side", "top_right_side"};

uint64_t mix(uint64_t x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

double smoothstep(double edge0, double edge1, double x) {
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

/**
 * Whether a pixel's centre lies in the tile's hexagon. Each side shared with a neighbour counts for
 * one of the two tiles only (the east, south-east and north-east sides belong to the neighbour),
 * so a map's pixels are each drawn once.
 */
bool insideHex(int x, int y, int w, int h) {
    const double qx = x + 0.5, qy = y + 0.5;
    const double points[7][2] = {{w / 2.0, 0}, {(double)w, h / 4.0}, {(double)w, 3 * h / 4.0}, {w / 2.0, (double)h},
                                 {0, 3 * h / 4.0}, {0, h / 4.0}, {w / 2.0, 0}};
    for (int e = 0; e < 6; ++e) {
        const double cross = (points[e + 1][0] - points[e][0]) * (qy - points[e][1]) -
                             (points[e + 1][1] - points[e][1]) * (qx - points[e][0]);
        // Edges in order: north-east, east, south-east (strict); south-west, west, north-west
        if (e < 3 ? cross <= 0.0 : cross < 0.0)
            return false;
    }
    return true;
}

/** The textures laid on the hexagon lattice, per tile pixel: channels values per pixel */
std::vector<double> latticeTexture(const Image& texture, int w, int h, int channels) {
    std::vector<double> out((size_t)w * h * channels, 0.0);
    if (texture.empty())
        return out;
    const int tw = texture.width, th = texture.height;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            // The lattice's steps (w, 0) and (w / 2, 3h / 4) become the texture's (tw, 0) and (0, th)
            const double px = x + 0.5, py = y + 0.5;
            const double u = tw * (px / w - 2.0 * py / (3.0 * h)) - 0.5, v = th * (4.0 * py / (3.0 * h)) - 0.5;
            const double fu = std::floor(u), fv = std::floor(v);
            const double ax = u - fu, ay = v - fv;
            const int x0 = (((int)fu % tw) + tw) % tw, y0 = (((int)fv % th) + th) % th;
            const int x1 = (x0 + 1) % tw, y1 = (y0 + 1) % th;
            for (int c = 0; c < channels; ++c) {
                const double value = (1 - ay) * ((1 - ax) * texture.sample(x0, y0, c) + ax * texture.sample(x1, y0, c)) +
                                     ay * ((1 - ax) * texture.sample(x0, y1, c) + ax * texture.sample(x1, y1, c));
                out[((size_t)y * w + x) * channels + c] = value;
            }
        }
    }
    return out;
}

/** Draws src over dst at (left, top), by src's alpha (the last channel) */
void drawOver(Image& dst, const Image& src, int left, int top) {
    const int a = src.channels - 1;
    const double maxValue = src.maxValue();
    for (int y = 0; y < src.height; ++y) {
        const int dy = top + y;
        if (dy < 0 || dy >= dst.height)
            continue;
        for (int x = 0; x < src.width; ++x) {
            const int dx = left + x;
            if (dx < 0 || dx >= dst.width)
                continue;
            const double alpha = src.sample(x, y, a) / maxValue;
            if (alpha <= 0.0)
                continue;
            const double below = dst.sample(dx, dy, a) / maxValue;
            const double out = alpha + below * (1.0 - alpha);
            for (int c = 0; c < a; ++c) {
                const double value = out > 0.0
                    ? (src.sample(x, y, c) * alpha + dst.sample(dx, dy, c) * below * (1.0 - alpha)) / out : 0.0;
                dst.setSample(dx, dy, c, (unsigned)std::lround(value));
            }
            dst.setSample(dx, dy, a, (unsigned)std::lround(out * maxValue));
        }
    }
}

int terrainAt(const std::vector<std::string>& grid, int column, int row) {
    return levelTerrain(grid[(size_t)row][(size_t)column]);
}

} // namespace


const Image& HexSet::tile(int variant, int terrain, int mask) const {
    if (terrain == 0)
        return plain.at((size_t)variant);
    return tiles.at((size_t)variant).at((size_t)terrain - 1).at((size_t)mask);
}


HexSet generateHexSet(const std::vector<Image>& terrains, const HexOptions& options) {
    const int n = (int)terrains.size();
    if (n < 2)
        throw std::invalid_argument("Hexagonal tiles need two or more terrains");
    if (n > 10)
        throw std::invalid_argument("Hexagonal tiles take up to ten terrains");
    const Image* first = nullptr;
    int channels = 2, depth = 8;
    for (const Image& t : terrains) {
        if (t.empty())
            continue;
        if (!first)
            first = &t;
        if (t.width != first->width || t.height != first->height)
            throw std::invalid_argument("The textures must all be the same size");
        if (t.channels >= 3)
            channels = 4;
        depth = std::max(depth, t.depth);
    }
    if (!first)
        throw std::invalid_argument("At least one terrain needs a texture");
    const int w = first->width;
    if (w % 2 != 0 || w < 8)
        throw std::invalid_argument("Hexagonal tiles need an even texture width of 8 pixels or more");
    // A regular hexagon w wide is 2w / sqrt(3) high; a multiple of 4 keeps the rows' overlap whole
    const int h = std::max(8, (int)std::lround(w * 2.0 / SQRT3 / 4.0) * 4);

    HexSet set;
    set.terrains = n;
    set.layered = n > 2;
    set.variants = std::max(1, options.variants);
    set.tileWidth = w;
    set.tileHeight = h;

    std::vector<std::vector<double>> textures;
    for (const Image& t : terrains)
        textures.push_back(t.empty() ? std::vector<double>((size_t)w * h * channels, 0.0)
                                     : latticeTexture(convertImage(t, channels, depth), w, h, channels));
    const double maxValue = depth == 16 ? 65535.0 : 255.0;

    // Seam shape, in a regular hexagon of circumradius 1 (width sqrt(3)), whatever the pixels'
    // proportions: the seams then meet at the same points on both sides of every shared edge
    const double blend = std::min(std::max(0.0, options.blend) * SQRT3, 0.35);
    double amplitude = std::max(0.0, options.roughness) * SQRT3;
    const double inset = std::min(0.62, blend + amplitude + 0.04);
    amplitude = std::max(0.0, std::min(amplitude, inset - 0.04 - blend));

    std::vector<char> inside((size_t)w * h);
    std::vector<double> X((size_t)w * h), Y((size_t)w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = (size_t)y * w + x;
            inside[i] = insideHex(x, y, w, h);
            X[i] = (x + 0.5 - w / 2.0) * SQRT3 / w;
            Y[i] = (y + 0.5 - h / 2.0) * 2.0 / h;
        }

    auto image = [&](const std::vector<double>& values) {
        Image out(w, h, channels, depth);
        for (size_t i = 0; i < inside.size(); ++i) {
            if (!inside[i])
                continue;
            for (int c = 0; c < channels; ++c)
                out.setSample((int)(i % w), (int)(i / w), c,
                              (unsigned)std::lround(std::clamp(values[i * channels + c], 0.0, maxValue)));
        }
        return out;
    };

    const int layers = set.layered ? n - 1 : 1;
    set.tiles.assign((size_t)set.variants, std::vector<std::vector<Image>>((size_t)layers));
    for (int v = 0; v < set.variants; ++v) {
        set.plain.push_back(image(textures[0]));
        for (int layer = 1; layer <= layers; ++layer) {
            for (int mask = 0; mask < HEX_MASKS; ++mask) {
                // A seam along every closed side: a few waves, still near the corners
                double phase[6][4];
                for (int k = 0; k < 6; ++k) {
                    uint64_t state = mix(options.seed ^ mix((uint64_t)v * 1000003u + (uint64_t)layer * 131u +
                                                            (uint64_t)mask * 7u + (uint64_t)k));
                    for (double& p : phase[k]) {
                        state = mix(state);
                        p = (double)(state >> 11) / 9007199254740992.0 * 2.0 * PI;
                    }
                }
                std::vector<double> values((size_t)w * h * channels, 0.0);
                const std::vector<double>& top = textures[(size_t)layer];
                const std::vector<double>& bottom = textures[0];
                for (size_t i = 0; i < inside.size(); ++i) {
                    if (!inside[i])
                        continue;
                    // A smooth minimum of the distances from the seams, which rounds the corners
                    // where two closed sides meet (and changes nothing where one seam is near)
                    double sum = 0.0;
                    for (int k = 0; k < 6; ++k) {
                        if (mask & (1 << k))
                            continue;
                        const double angle = k * PI / 3.0, cs = std::cos(angle), sn = std::sin(angle);
                        const double s = SQRT3 / 2.0 - (X[i] * cs + Y[i] * sn);       // in from the side
                        const double t = std::clamp(0.5 + (-X[i] * sn + Y[i] * cs), 0.0, 1.0); // along it
                        const double window = smoothstep(0.12, 0.32, t) * smoothstep(0.12, 0.32, 1.0 - t);
                        double wave = 0.0;
                        for (int f = 0; f < 4; ++f)
                            wave += std::sin(2.0 * PI * (f + 1) * t + phase[k][f]) / (f + 1);
                        sum += std::exp(-(s - inset - amplitude * window * wave / 2.0833) / ROUNDING);
                    }
                    const double d = sum > 0.0 ? -ROUNDING * std::log(sum) : std::numeric_limits<double>::infinity();
                    const double weight = blend > 0.0 ? smoothstep(-blend, blend, d) : (d > 0.0 ? 1.0 : 0.0);
                    for (int c = 0; c < channels; ++c) {
                        const size_t at = i * channels + c;
                        if (set.layered)
                            values[at] = c == channels - 1 ? top[at] * weight : top[at];
                        else
                            values[at] = bottom[at] + (top[at] - bottom[at]) * weight;
                    }
                }
                set.tiles[(size_t)v][(size_t)layer - 1].push_back(image(values));
            }
        }
    }
    return set;
}


std::vector<HexCell> hexSheetCells(const HexSet& set) {
    const int layers = set.layered ? set.terrains - 1 : 1;
    const int blockRows = 1 + 8 * layers;
    std::vector<HexCell> cells;
    for (int v = 0; v < set.variants; ++v) {
        cells.push_back({0, v * blockRows, v, 0, 0});
        for (int layer = 1; layer <= layers; ++layer)
            for (int mask = 0; mask < HEX_MASKS; ++mask)
                cells.push_back({mask % 8, v * blockRows + 1 + (layer - 1) * 8 + mask / 8, v, layer, mask});
    }
    return cells;
}


Image composeHexSheet(const HexSet& set, int padding) {
    const int layers = set.layered ? set.terrains - 1 : 1;
    const int rows = set.variants * (1 + 8 * layers);
    const Image& sample = set.plain.at(0);
    const int strideX = set.tileWidth + 2 * padding, strideY = set.tileHeight + 2 * padding;
    Image sheet(8 * strideX, rows * strideY, sample.channels, sample.depth);
    for (const HexCell& cell : hexSheetCells(set))
        sheet.blit(set.tile(cell.variant, cell.terrain, cell.mask), padding + cell.column * strideX,
                   padding + cell.row * strideY);
    return sheet;
}


int hexMask(const std::vector<std::string>& grid, int column, int row, int terrain) {
    const int rows = (int)grid.size(), columns = (int)grid[0].size();
    const int (*offsets)[2] = row % 2 == 0 ? EVEN : ODD;
    int mask = 0;
    for (int k = 0; k < 6; ++k) {
        const int c = column + offsets[k][0], r = row + offsets[k][1];
        // Beyond the map counts as the lowest terrain, as for blob tiles
        if (c >= 0 && r >= 0 && c < columns && r < rows && terrainAt(grid, c, r) >= terrain)
            mask |= 1 << k;
    }
    return mask;
}


Image renderHexMap(const HexSet& set, const std::vector<std::string>& grid) {
    if (grid.size() < 2 || grid[0].size() < 2)
        throw std::invalid_argument("renderHexMap: the grid must be at least 2x2");
    for (const std::string& row : grid) {
        if (row.size() != grid[0].size())
            throw std::invalid_argument("renderHexMap: grid rows must all be the same length");
        for (char c : row)
            if (levelTerrain(c) >= set.terrains)
                throw std::invalid_argument(std::string("renderHexMap: no terrain ") + c + " in this tile set");
    }
    const int rows = (int)grid.size(), columns = (int)grid[0].size();
    const int w = set.tileWidth, h = set.tileHeight;
    const Image& sample = set.plain.at(0);
    Image map(columns * w + w / 2, (rows - 1) * (3 * h / 4) + h, sample.channels, sample.depth);
    auto place = [&](int column, int row, int terrain, int mask) {
        const int variant = (int)(positionHash(column, row) % (uint32_t)set.variants);
        drawOver(map, set.tile(variant, terrain, mask), column * w + (row % 2) * (w / 2), row * (3 * h / 4));
    };
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column) {
            const int t = terrainAt(grid, column, row);
            if (set.layered || t == 0)
                place(column, row, 0, 0);
            else
                place(column, row, 1, hexMask(grid, column, row, 1));
        }
    if (set.layered)
        for (int layer = 1; layer < set.terrains; ++layer)
            for (int row = 0; row < rows; ++row)
                for (int column = 0; column < columns; ++column)
                    if (terrainAt(grid, column, row) >= layer)
                        place(column, row, layer, hexMask(grid, column, row, layer));
    return map;
}


std::vector<std::string> hexPreviewGrid(const HexSet& set) {
    std::vector<std::string> grid = {
        "............",
        "..11111.....",
        ".1122211..1.",
        ".12222211.1.",
        ".122.2211...",
        ".1122211..11",
        "..111.....11",
        "...1........",
        "............",
    };
    for (std::string& row : grid)
        for (char& c : row)
            if (c != '.' && c - '0' >= set.terrains)
                c = (char)('0' + set.terrains - 1);
    return grid;
}


std::string hexJson(const HexSet& set, const ExportInfo& info) {
    const int layers = set.layered ? set.terrains - 1 : 1;
    std::ostringstream out;
    out << "{\n"
        << "  \"image\": " << jsonString(info.image) << ",\n"
        << "  \"imageWidth\": " << info.imageWidth << ",\n"
        << "  \"imageHeight\": " << info.imageHeight << ",\n"
        << "  \"tileWidth\": " << set.tileWidth << ",\n"
        << "  \"tileHeight\": " << set.tileHeight << ",\n"
        << "  \"columns\": 8,\n"
        << "  \"rows\": " << set.variants * (1 + 8 * layers) << ",\n"
        << "  \"padding\": " << info.padding << ",\n"
        << "  \"layout\": \"hex\",\n"
        << "  \"kind\": \"hex\",\n"
        << "  \"layered\": " << (set.layered ? "true" : "false") << ",\n"
        << "  \"projection\": \"hexagonal\",\n"
        << "  \"hexagons\": \"pointy top, odd rows half a tile right, rows " << 3 * set.tileHeight / 4
        << " pixels apart\",\n"
        << "  \"neighbourBits\": {\"E\": 1, \"SE\": 2, \"SW\": 4, \"W\": 8, \"NW\": 16, \"NE\": 32},\n"
        << "  \"terrains\": [";
    for (int t = 0; t < set.terrains; ++t)
        out << (t ? ", " : "") << jsonString(info.terrainName(t));
    out << "],\n"
        << "  \"variants\": " << set.variants << ",\n"
        << "  \"frames\": 1,\n"
        << "  \"tiles\": [\n";
    bool firstTile = true;
    for (const HexCell& cell : hexSheetCells(set)) {
        out << (firstTile ? "" : ",\n") << "    {\"index\": " << cell.row * 8 + cell.column << ", \"column\": " << cell.column
            << ", \"row\": " << cell.row << ", \"x\": " << info.padding + cell.column * (set.tileWidth + 2 * info.padding)
            << ", \"y\": " << info.padding + cell.row * (set.tileHeight + 2 * info.padding) << ", \"variant\": " << cell.variant
            << ", \"terrain\": " << cell.terrain << ", \"neighbours\": " << cell.mask
            << (cell.terrain == 0 ? ", \"plain\": true" : "") << "}";
        firstTile = false;
    }
    out << "\n  ]\n}\n";
    return out.str();
}


std::string godotHexTileset(const HexSet& set, const ExportInfo& info) {
    const int n = set.terrains;
    auto godotTerrain = [&](int t) { return n - 1 - t; }; // the highest terrain first, as for blob tiles
    std::ostringstream out;
    out << "[gd_resource type=\"TileSet\" load_steps=3 format=3]\n\n"
        << "[ext_resource type=\"Texture2D\" path=" << quoted(info.image) << " id=\"1_sheet\"]\n\n"
        << "[sub_resource type=\"TileSetAtlasSource\" id=\"TileSetAtlasSource_sheet\"]\n"
        << "texture = ExtResource(\"1_sheet\")\n"
        << "texture_region_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n";
    if (info.padding > 0)
        out << "margins = Vector2i(" << info.padding << ", " << info.padding << ")\n"
            << "separation = Vector2i(" << 2 * info.padding << ", " << 2 * info.padding << ")\n";
    for (const HexCell& cell : hexSheetCells(set)) {
        const std::string key = std::to_string(cell.column) + ":" + std::to_string(cell.row) + "/";
        out << key << "0 = 0\n";
        if (cell.terrain == 0)
            continue; // the plain lowest terrain is drawn under the terrains, not painted
        const std::string tile = key + "0/";
        const int g = godotTerrain(cell.terrain);
        out << tile << "terrain_set = 0\n" << tile << "terrain = " << g << "\n";
        for (int k = 0; k < 6; ++k)
            if (cell.mask & (1 << k))
                out << tile << "terrains_peering_bit/" << GODOT_SIDES[k] << " = " << g << "\n";
    }
    out << "\n[resource]\n"
        << "tile_shape = 3\n"
        << "tile_layout = 0\n"
        << "tile_offset_axis = 0\n"
        << "tile_size = Vector2i(" << set.tileWidth << ", " << set.tileHeight << ")\n"
        << "terrain_set_0/mode = 2\n";
    for (int t = n - 1; t >= 1; --t) {
        const std::array<double, 3> rgb = averageColor(set.tile(0, t, HEX_MASKS - 1));
        std::ostringstream color;
        color.precision(4);
        color << "Color(" << rgb[0] << ", " << rgb[1] << ", " << rgb[2] << ", 1)";
        out << "terrain_set_0/terrain_" << godotTerrain(t) << "/name = " << quoted(info.terrainName(t)) << "\n"
            << "terrain_set_0/terrain_" << godotTerrain(t) << "/color = " << color.str() << "\n";
    }
    out << "sources/0 = SubResource(\"TileSetAtlasSource_sheet\")\n";
    return out.str();
}

} // namespace ct

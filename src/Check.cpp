#include "Check.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <utility>

namespace ct {

namespace {

// A small JSON reader: enough for the sheet descriptions this program writes
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    const Json* get(const std::string& key) const {
        for (const auto& member : members)
            if (member.first == key)
                return &member.second;
        return nullptr;
    }
};

class JsonReader {
public:
    explicit JsonReader(const std::string& text) : s_(text) {}

    Json document() {
        Json value = read();
        space();
        if (i_ != s_.size())
            fail("text after the end");
        return value;
    }

private:
    const std::string& s_;
    size_t i_ = 0;

    [[noreturn]] void fail(const std::string& what) const {
        throw std::invalid_argument("The sheet description is not valid JSON (" + what + " at character " +
                                    std::to_string(i_ + 1) + ")");
    }

    void space() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r'))
            ++i_;
    }

    bool take(char c) {
        space();
        if (i_ < s_.size() && s_[i_] == c) {
            ++i_;
            return true;
        }
        return false;
    }

    void expect(char c) {
        if (!take(c))
            fail(std::string("expected '") + c + "'");
    }

    bool word(const char* w) {
        const size_t n = std::char_traits<char>::length(w);
        if (s_.compare(i_, n, w) == 0) {
            i_ += n;
            return true;
        }
        return false;
    }

    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (i_ >= s_.size())
                fail("unfinished string");
            char c = s_[i_++];
            if (c == '"')
                return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= s_.size())
                fail("unfinished escape");
            c = s_[i_++];
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                if (i_ + 4 > s_.size())
                    fail("short \\u escape");
                const unsigned code = (unsigned)std::strtoul(s_.substr(i_, 4).c_str(), nullptr, 16);
                i_ += 4;
                // Characters of the first plane, as UTF-8
                if (code < 0x80) {
                    out += (char)code;
                } else if (code < 0x800) {
                    out += (char)(0xc0 | (code >> 6));
                    out += (char)(0x80 | (code & 0x3f));
                } else {
                    out += (char)(0xe0 | (code >> 12));
                    out += (char)(0x80 | ((code >> 6) & 0x3f));
                    out += (char)(0x80 | (code & 0x3f));
                }
                break;
            }
            default: out += c;
            }
        }
    }

    Json read() {
        space();
        if (i_ >= s_.size())
            fail("missing value");
        Json value;
        const char c = s_[i_];
        if (c == '{') {
            ++i_;
            value.type = Json::Object;
            if (take('}'))
                return value;
            do {
                std::string key = string();
                expect(':');
                value.members.emplace_back(std::move(key), read());
            } while (take(','));
            expect('}');
        } else if (c == '[') {
            ++i_;
            value.type = Json::Array;
            if (take(']'))
                return value;
            do
                value.items.push_back(read());
            while (take(','));
            expect(']');
        } else if (c == '"') {
            value.type = Json::String;
            value.text = string();
        } else if (word("true")) {
            value.type = Json::Bool;
            value.boolean = true;
        } else if (word("false")) {
            value.type = Json::Bool;
        } else if (word("null")) {
            value.type = Json::Null;
        } else {
            const char* start = s_.c_str() + i_;
            char* end = nullptr;
            value.number = std::strtod(start, &end);
            if (end == start)
                fail("unexpected character");
            value.type = Json::Number;
            i_ += (size_t)(end - start);
        }
        return value;
    }
};

int integer(const Json& object, const std::string& key, bool required = true, int fallback = 0) {
    const Json* value = object.get(key);
    if (!value || value->type != Json::Number) {
        if (required)
            throw std::invalid_argument("The sheet description has no number \"" + key + "\"");
        return fallback;
    }
    return (int)std::lround(value->number);
}

void numbers(const Json& object, const std::string& key, int (&out)[4]) {
    const Json* value = object.get(key);
    if (!value || value->type != Json::Array || value->items.size() != 4)
        throw std::invalid_argument("A corner tile in the sheet description has no \"" + key + "\" (four numbers)");
    for (int i = 0; i < 4; ++i)
        out[i] = (int)std::lround(value->items[i].number);
}

// Neighbour bits of blob and path tiles, clockwise from north
enum : int { N = 1, NE = 2, E = 4, SE = 8, S = 16, SW = 32, W = 64, NW = 128 };

bool has(const CheckTile& t, int bit) {
    return (t.neighbours & bit) != 0;
}

} // namespace


bool tilesCanTouch(const SheetDescription& d, const CheckTile& a, const CheckTile& b, bool across) {
    if (a.frame != b.frame)
        return false;
    if (d.kind == "corner") {
        return across ? a.corners[1] == b.corners[0] && a.corners[3] == b.corners[2] && a.edges[1] == b.edges[3]
                      : a.corners[2] == b.corners[0] && a.corners[3] == b.corners[1] && a.edges[2] == b.edges[0];
    }
    // Blob and path tiles: "top" cells hold the tile's terrain; plain tiles are the lowest terrain
    const bool topA = !a.plain, topB = !b.plain;
    if (d.layered) {
        // Each terrain is a layer of its own over transparency: tiles meet tiles of their layer
        if (topA != topB || (topA && a.terrain != b.terrain))
            return false;
        if (!topA)
            return true;
    }
    const int toward = across ? E : S, back = across ? W : N;
    if ((topA && has(a, toward) != topB) || (topB && has(b, back) != topA))
        return false;
    if (d.kind != "blob" || !topA || !topB)
        return true;
    // Blob corners: a corner bit is set when both of its sides and the corner cell are top
    if (across)
        return (!has(a, N) || has(a, NE) == has(b, N)) && (!has(b, N) || has(b, NW) == has(a, N)) &&
               (!has(a, S) || has(a, SE) == has(b, S)) && (!has(b, S) || has(b, SW) == has(a, S));
    return (!has(a, E) || has(a, SE) == has(b, E)) && (!has(b, E) || has(b, NE) == has(a, E)) &&
           (!has(a, W) || has(a, SW) == has(b, W)) && (!has(b, W) || has(b, NW) == has(a, W));
}

namespace {

int largestDifference(const unsigned char* p, const unsigned char* q) {
    int largest = 0;
    for (int c = 0; c < 4; ++c)
        largest = std::max(largest, std::abs((int)p[c] - (int)q[c]));
    return largest;
}

} // namespace


SheetDescription parseSheetDescription(const std::string& text) {
    const Json json = JsonReader(text).document();
    if (json.type != Json::Object)
        throw std::invalid_argument("The sheet description is not a JSON object");
    SheetDescription d;
    if (const Json* image = json.get("image"))
        d.image = image->text;
    d.imageWidth = integer(json, "imageWidth", false);
    d.imageHeight = integer(json, "imageHeight", false);
    d.tileWidth = integer(json, "tileWidth");
    d.tileHeight = integer(json, "tileHeight");
    const Json* kind = json.get("kind");
    if (!kind || kind->type != Json::String)
        throw std::invalid_argument("The sheet description has no \"kind\"");
    d.kind = kind->text;
    if (d.kind == "hex")
        throw std::invalid_argument("Hexagonal sheets can't be checked yet: --check takes corner, blob and path sheets");
    if (d.kind != "corner" && d.kind != "blob" && d.kind != "path")
        throw std::invalid_argument("Unknown tile kind \"" + d.kind + "\" in the sheet description");
    const Json* layout = json.get("layout");
    if (layout && layout->text.rfind("rpgmaker", 0) == 0)
        throw std::invalid_argument("RPG Maker sheets hold parts of tiles, which RPG Maker puts together; they "
                                    "cannot be checked tile by tile");
    if (const Json* layered = json.get("layered"))
        d.layered = layered->boolean;
    if (const Json* projection = json.get("projection"))
        d.isometric = projection->text == "isometric";
    if (const Json* terrains = json.get("terrains"))
        d.terrains = std::max(2, (int)terrains->items.size());
    const Json* tiles = json.get("tiles");
    if (!tiles || tiles->type != Json::Array)
        throw std::invalid_argument("The sheet description has no \"tiles\"");
    for (const Json& t : tiles->items) {
        CheckTile tile;
        tile.index = integer(t, "index", false);
        tile.x = integer(t, "x");
        tile.y = integer(t, "y");
        tile.id = integer(t, "id");
        tile.variant = integer(t, "variant", false);
        tile.frame = integer(t, "frame", false);
        if (d.kind == "corner") {
            numbers(t, "corners", tile.corners);
            numbers(t, "edges", tile.edges);
        } else {
            tile.terrain = integer(t, "terrain", false);
            tile.neighbours = integer(t, "neighbours", false);
            const Json* plain = t.get("plain");
            tile.plain = plain && plain->boolean;
        }
        d.tiles.push_back(tile);
    }
    return d;
}


CheckReport checkSheet(const Image& sheetImage, const SheetDescription& d, double tolerance) {
    if (d.isometric)
        throw std::invalid_argument("Isometric sheets cannot be checked: their tiles meet along the diamonds' sides");
    if ((d.imageWidth && d.imageWidth != sheetImage.width) || (d.imageHeight && d.imageHeight != sheetImage.height))
        throw std::invalid_argument("The sheet is " + std::to_string(sheetImage.width) + "x" +
                                    std::to_string(sheetImage.height) + " but its description says " +
                                    std::to_string(d.imageWidth) + "x" + std::to_string(d.imageHeight));
    const int w = d.tileWidth, h = d.tileHeight;
    if (w < 1 || h < 1)
        throw std::invalid_argument("The sheet description has no tile size");
    for (const CheckTile& t : d.tiles)
        if (t.x < 0 || t.y < 0 || t.x + w > sheetImage.width || t.y + h > sheetImage.height)
            throw std::invalid_argument("Tile " + std::to_string(t.index) + " lies outside the sheet");
    const Image sheet = convertImage(sheetImage, 4, 8);

    CheckReport report;
    for (const CheckTile& a : d.tiles) {
        for (const CheckTile& b : d.tiles) {
            for (bool across : {true, false}) {
                if (!tilesCanTouch(d, a, b, across))
                    continue;
                ++report.pairs;
                const int length = across ? h : w;
                double steps = 0.0, usual = 0.0;
                int jumps = 0;
                for (int k = 0; k < length; ++k) {
                    // The touching pixels, and the pixels beside them inside each tile
                    const int ax = across ? a.x + w - 1 : a.x + k, ay = across ? a.y + k : a.y + h - 1;
                    const int bx = across ? b.x : b.x + k, by = across ? b.y + k : b.y;
                    const int ix = across ? -1 : 0, iy = across ? 0 : -1;
                    const int step = largestDifference(sheet.at(ax, ay), sheet.at(bx, by));
                    double inside = 0.0;
                    if ((across ? w : h) > 1)
                        inside = (largestDifference(sheet.at(ax, ay), sheet.at(ax + ix, ay + iy)) +
                                  largestDifference(sheet.at(bx, by), sheet.at(bx - ix, by - iy))) / 2.0;
                    steps += step;
                    usual += inside;
                    if (step > 3.0 * inside + tolerance)
                        ++jumps;
                }
                const double share = (double)jumps / length;
                if (share > 0.1)
                    report.problems.push_back({&a, &b, across, steps / length, usual / length, share});
            }
        }
    }
    std::sort(report.problems.begin(), report.problems.end(), [](const SeamProblem& x, const SeamProblem& y) {
        return x.share != y.share ? x.share > y.share : x.step > y.step;
    });
    return report;
}

} // namespace ct

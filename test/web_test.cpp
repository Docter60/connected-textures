/**
 * @file web_test.cpp
 *
 * Calls the web version's functions (web/web.cpp) the way the page does, built natively
 */
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct CtWebResult;

extern "C" {
const char* ct_web_error();
CtWebResult* ct_web_generate(int count, const uint8_t* const* pixels, int width, int height, const char* names,
                             const char* layoutName, int variants, double seed, const char* settingsText, int isometric);
void ct_web_free(CtWebResult* result);
int ct_web_sheet_width(const CtWebResult* r);
int ct_web_sheet_height(const CtWebResult* r);
const uint8_t* ct_web_sheet_pixels(const CtWebResult* r);
int ct_web_preview_width(const CtWebResult* r);
int ct_web_preview_height(const CtWebResult* r);
const uint8_t* ct_web_preview_pixels(const CtWebResult* r);
const uint8_t* ct_web_mask_pixels(CtWebResult* r);
const char* ct_web_export(CtWebResult* r, const char* kind, const char* image);
}

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
    if (!condition) {
        std::printf("FAILED: %s (%s)\n", what.c_str(), ct_web_error());
        ++failures;
    }
}

std::vector<uint8_t> texture(int size, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> pixels((size_t)size * size * 4);
    for (int i = 0; i < size * size; ++i) {
        const int noise = (i * 7919) % 31;
        pixels[i * 4] = (uint8_t)(r + noise);
        pixels[i * 4 + 1] = (uint8_t)(g + noise);
        pixels[i * 4 + 2] = (uint8_t)(b + noise);
        pixels[i * 4 + 3] = 255;
    }
    return pixels;
}

bool contains(const char* text, const char* part) {
    return text && std::strstr(text, part);
}

} // namespace


int main() {
    const int size = 32;
    const std::vector<uint8_t> grass = texture(size, 40, 140, 40), sand = texture(size, 200, 180, 100),
                               water = texture(size, 30, 60, 180);
    const uint8_t* two[] = {sand.data(), grass.data()};
    const uint8_t* three[] = {water.data(), sand.data(), grass.data()};

    // Dual grid, two terrains, with settings text and every engine file
    CtWebResult* dual = ct_web_generate(2, two, size, size, "sand\ngrass", "dual", 2, 7, "blend = 0.2\n# a comment\n", 0);
    check(dual, "dual set generates");
    if (dual) {
        check(ct_web_sheet_width(dual) > 0 && ct_web_sheet_height(dual) > 0, "dual sheet has a size");
        check(ct_web_sheet_pixels(dual) != nullptr, "dual sheet has pixels");
        check(ct_web_preview_width(dual) > 0 && ct_web_preview_pixels(dual) != nullptr, "dual preview");
        check(ct_web_mask_pixels(dual) != nullptr, "dual mask");
        check(contains(ct_web_export(dual, "tiled", "tiles.png"), "<tileset"), "Tiled file");
        check(contains(ct_web_export(dual, "tiled", "tiles.png"), "sand"), "Tiled file has the terrain names");
        check(contains(ct_web_export(dual, "godot", "tiles.png"), "TileSet"), "Godot file");
        check(contains(ct_web_export(dual, "json", "tiles.png"), "\"tiles\""), "JSON file");
        check(contains(ct_web_export(dual, "gml", "tiles.png"), "function"), "GML script");
        check(contains(ct_web_export(dual, "gml1", "tiles.png"), "tiles"), "GML 1 script");
        check(contains(ct_web_export(dual, "gdscript", "tiles.png"), "extends"), "GDScript");
        check(contains(ct_web_export(dual, "godot-shader", "tiles.png"), "shader_type"), "Godot shader");
        check(contains(ct_web_export(dual, "glsl", "tiles.png"), "#version"), "GLSL shader");
        check(contains(ct_web_export(dual, "gm-shader-fsh", "tiles.png"), "gl_FragColor"), "GameMaker fragment shader");
        check(contains(ct_web_export(dual, "gm-shader-vsh", "tiles.png"), "gl_Position"), "GameMaker vertex shader");
        check(contains(ct_web_export(dual, "gm-shader-setup", "tiles.png"), "shd_tiles"), "GameMaker shader setup");
        check(contains(ct_web_export(dual, "ldtk", "tiles.png"), "\"jsonVersion\""), "LDtk project");
        const char* unity = ct_web_export(dual, "unity", "tiles.png");
        check(contains(unity, "tiles.png.meta\x1f") && contains(unity, "tiles_sand.asset\x1f") &&
                  contains(unity, "tiles_grass.asset.meta\x1f"),
              "Unity files");
        check(ct_web_export(dual, "gamemaker", "tiles.png") == nullptr, "GameMaker auto tiles need a GameMaker layout");
        check(ct_web_export(dual, "nonsense", "tiles.png") == nullptr, "unknown file kind");
        // the same seed gives the same sheet
        CtWebResult* again = ct_web_generate(2, two, size, size, "", "dual", 2, 7, "blend = 0.2", 0);
        check(again && std::memcmp(ct_web_sheet_pixels(dual), ct_web_sheet_pixels(again),
                                   (size_t)ct_web_sheet_width(dual) * ct_web_sheet_height(dual) * 4) == 0,
              "same seed, same sheet");
        ct_web_free(again);
        ct_web_free(dual);
    }

    // GameMaker, three terrains, blob, paths, isometric
    CtWebResult* gm = ct_web_generate(2, two, size, size, "", "gamemaker", 1, 1, "", 0);
    check(gm && contains(ct_web_export(gm, "gamemaker", "tiles.png"), "tiles"), "GameMaker auto tiles");
    ct_web_free(gm);
    CtWebResult* terrains = ct_web_generate(3, three, size, size, "water\nsand\ngrass", "dual", 1, 1, "", 0);
    check(terrains != nullptr, "three terrains");
    ct_web_free(terrains);
    CtWebResult* blob = ct_web_generate(2, two, size, size, "", "blob", 1, 1, "", 0);
    check(blob && ct_web_export(blob, "gdscript", "tiles.png") == nullptr, "no GDScript for blob sets");
    ct_web_free(blob);
    CtWebResult* paths = ct_web_generate(2, two, size, size, "", "paths", 1, 1, "", 0);
    check(paths != nullptr, "paths");
    ct_web_free(paths);
    CtWebResult* iso = ct_web_generate(2, two, size, size, "", "dual", 1, 1, "", 1);
    check(iso && ct_web_sheet_width(iso) > 0, "isometric");
    check(iso && ct_web_export(iso, "gml", "tiles.png") == nullptr, "no GML for isometric sets");
    check(iso && ct_web_export(iso, "unity", "tiles.png") == nullptr, "no Unity files for isometric sets");
    ct_web_free(iso);

    // Mistakes come back as messages
    check(ct_web_generate(2, two, size, size, "", "nonsense", 1, 1, "", 0) == nullptr, "unknown layout");
    check(ct_web_generate(2, two, size, size, "", "dual", 1, 1, "nonsense = 1", 0) == nullptr, "unknown setting");
    check(std::strstr(ct_web_error(), "nonsense") != nullptr, "the message names the setting");
    check(ct_web_generate(2, two, size, size, "", "legacy", 3, 1, "", 0) == nullptr, "variants need a layout for them");
    check(ct_web_generate(3, three, size, size, "", "rpgmaker", 1, 1, "", 0) == nullptr, "RPG Maker holds two terrains");
    check(ct_web_generate(1, two, size, size, "", "dual", 1, 1, "", 0) == nullptr, "one terrain is not enough");

    std::printf(failures ? "%d web function checks failed\n" : "All web function checks passed\n", failures);
    return failures ? 1 : 0;
}

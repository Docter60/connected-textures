/**
 * @file web.cpp
 *
 * The functions the web page (index.html) calls in the WebAssembly build: terrains in as RGBA
 * pixels, the sheet and a preview out as RGBA pixels, and the engine files as text
 */
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <exception>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Export.h"
#include "Level.h"
#include "Package.h"
#include "Scripts.h"
#include "Settings.h"
#include "TileSet.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define CT_WEB EMSCRIPTEN_KEEPALIVE
#else
#define CT_WEB
#endif

/** A generated tile set and what the page reads from it */
struct CtWebResult {
    ct::TileSet set;
    ct::Layout layout = ct::Layout::Dual;
    ct::Image sheet, preview, mask, normal;
    int padding = 0;
    double normalMap = 0.0;   ///< strength of the normal map sheet (0: none)
    double frameRate = 8.0;
    std::vector<std::string> names;
    std::string text;
    ct::Image map;            ///< the last map drawn by ct_web_render
    ct::LevelGrid level;      ///< the painted level, for level files (empty: the preview's map)
};
using Result = CtWebResult;

namespace {

std::string lastError;

ct::Image rgba(const ct::Image& image) {
    return ct::convertImage(image, 4, 8);
}

/** The checks the command line makes before generating (see main.cpp) */
void checkLayout(const ct::LayoutInfo& layout, const ct::Settings& settings, ct::GradientParams& params, int terrains,
                 int variants, int width, int height, bool isometric, std::vector<std::string>& warnings) {
    const std::string name = layout.name;
    if (terrains < 2 || terrains > 8)
        throw std::invalid_argument("Give 2 to 8 terrains");
    if (layout.kind != ct::TileKind::Corner) {
        if (width % 2 != 0 || height % 2 != 0)
            throw std::invalid_argument("The " + name + " layout needs an even tile width and height");
        ct::GradientParams quarter = ct::quarterParams(params);
        const double requested = quarter.blend;
        ct::validateParams(quarter);
        if (quarter.blend < requested)
            warnings.push_back("blend is too wide for blob tiles with this seam; using " +
                               std::to_string(quarter.blend / 2.0));
    }
    if (variants > 1 && !layout.variants)
        throw std::invalid_argument("The " + name + " layout cannot hold several variants");
    if (settings.frames > 1 && !layout.frames)
        throw std::invalid_argument("The " + name + " layout cannot hold animation frames");
    if (terrains > 2 && !layout.terrains)
        throw std::invalid_argument("The " + name + " layout holds two terrains only");
    if (settings.crossings > 1 && !layout.crossings)
        throw std::invalid_argument("The " + name + " layout cannot hold several crossings per edge; use dual");
    if (settings.follow > 0.0 && layout.kind != ct::TileKind::Corner)
        throw std::invalid_argument("follow needs a corner layout (dual, legacy or gamemaker16)");
    const bool rpgMaker = layout.layout == ct::Layout::RpgMaker || layout.layout == ct::Layout::RpgMakerXp;
    if (settings.padding > 0 && rpgMaker)
        throw std::invalid_argument("RPG Maker autotiles cannot have padding");
    if (isometric) {
        if (width != height)
            throw std::invalid_argument("Isometric tiles need square textures");
        if (layout.layout == ct::Layout::GameMaker || layout.layout == ct::Layout::GameMaker16 || rpgMaker)
            throw std::invalid_argument("GameMaker and RPG Maker tile sets are square; use isometric with dual, "
                                        "legacy, blob or paths");
    }
}

/** The checks the command line makes before writing an engine file of kind k (see main.cpp) */
void checkExport(const Result& r, const std::string& k) {
    const ct::TileSet& set = r.set;
    const bool rpgMaker = r.layout == ct::Layout::RpgMaker || r.layout == ct::Layout::RpgMakerXp;
    const bool corner = set.kind == ct::TileKind::Corner;
    const bool script = k == "gml" || k == "gml1" || k == "gdscript";
    const bool shader = k == "godot-shader" || k == "glsl" || k.rfind("gm-shader", 0) == 0;
    if (k == "gamemaker" && r.layout != ct::Layout::GameMaker && r.layout != ct::Layout::GameMaker16)
        throw std::invalid_argument("GameMaker auto tiles need the gamemaker or gamemaker16 layout");
    if (script && rpgMaker)
        throw std::invalid_argument("RPG Maker layouts are placed by RPG Maker itself, not by scripts");
    if (k == "gdscript" && !corner)
        throw std::invalid_argument("The GDScript is for corner layouts (dual, legacy, gamemaker16); blob and path "
                                    "layouts use Godot's terrains");
    if (k == "gml1" && (set.frames > 1 || (!corner && set.terrains > 2)))
        throw std::invalid_argument("GameMaker 1 scripts place still tiles, and blob and path tiles of two terrains only");
    if (k == "gml1" && !corner && set.variants > 1)
        throw std::invalid_argument("GameMaker 1 scripts place blob and path tiles of a single variant");
    if (set.isometric && (k == "gamemaker" || script || shader || k == "unity" || k == "ldtk"))
        throw std::invalid_argument("Isometric sets work with Tiled, Godot and JSON; the other files are for square "
                                    "tiles");
    if (shader) {
        if (rpgMaker)
            throw std::invalid_argument("RPG Maker layouts are drawn by RPG Maker itself, not by shaders");
        if (!corner && set.terrains > 2)
            throw std::invalid_argument("Runtime shaders need corner tiles, or blob and path tiles of two terrains");
        if (set.terrains > 5)
            throw std::invalid_argument("The weight mask holds up to five terrains");
    }
}

} // namespace


extern "C" {

/** The message of the last failure, or a warning after a success ("" if none) */
CT_WEB const char* ct_web_error() {
    return lastError.c_str();
}


/**
 * Generates a tile set
 *
 * @param count number of terrains, lowest first
 * @param pixels per terrain: width * height RGBA pixels, or null for a transparent terrain
 * @param names a name per terrain for the engine files, separated by newlines
 * @param settingsText the text of a settings file ("key = value" lines)
 * @param seed a whole number; a double holds every seed a page needs
 * @param tileSeeds seeds of single corner tiles, as "id=seed" pairs separated by commas (or empty)
 * @return a handle for the other functions, or null (see ct_web_error)
 */
CT_WEB Result* ct_web_generate(int count, const uint8_t* const* pixels, int width, int height, const char* names,
                               const char* layoutName, int variants, double seed, const char* settingsText,
                               int isometric, const char* tileSeeds) {
    try {
        const auto layout = ct::findLayout(layoutName ? layoutName : "");
        if (!layout)
            throw std::invalid_argument(std::string("Unknown layout ") + (layoutName ? layoutName : ""));
        if (width <= 0 || height <= 0)
            throw std::invalid_argument("The textures are empty");
        ct::Settings settings;
        ct::applySettingsText(settings, settingsText ? settingsText : "", "settings");

        ct::TileSetInputs inputs;
        for (int t = 0; t < count; ++t) {
            if (!pixels[t]) {
                inputs.terrains.emplace_back();
                continue;
            }
            ct::Image image(width, height, 4, 8);
            std::memcpy(image.pixels.data(), pixels[t], (size_t)width * height * 4);
            const int band = (int)std::lround(settings.tileable.fraction(std::min(width, height)) * std::min(width, height));
            inputs.terrains.push_back(ct::makeTileable(image, band));
        }

        std::vector<std::string> warnings;
        const ct::LayoutInfo& info = ct::layoutInfo(*layout);
        ct::TileSetOptions options;
        options.params = ct::resolveSettings(settings, width, height, warnings);
        checkLayout(info, settings, options.params, count, std::max(1, variants), width, height, isometric != 0,
                    warnings);
        options.seed = (uint64_t)seed;
        options.kind = info.kind;
        options.variants = std::max(1, variants);
        options.isometric = isometric != 0;
        ct::applyTileSetSettings(settings, width, height, options);
        std::istringstream pairs(tileSeeds ? tileSeeds : "");
        std::string pair;
        while (std::getline(pairs, pair, ',')) {
            const size_t equals = pair.find('=');
            if (equals == std::string::npos)
                continue;
            options.tileSeeds[std::stoi(pair.substr(0, equals))] = std::stoull(pair.substr(equals + 1));
        }

        auto result = std::make_unique<Result>();
        result->set = ct::generateTileSet(inputs, options);
        result->layout = *layout;
        result->padding = settings.padding;
        result->frameRate = settings.frameRate;
        result->normalMap = settings.normalMap;
        result->sheet = rgba(ct::composeSheet(result->set, *layout, 0, settings.padding));
        result->preview = rgba(ct::renderPreview(result->set));
        std::istringstream nameLines(names ? names : "");
        std::string line;
        while (std::getline(nameLines, line))
            result->names.push_back(line);
        lastError.clear();
        for (const std::string& warning : warnings)
            lastError += (lastError.empty() ? "" : "\n") + warning;
        return result.release();
    } catch (const std::exception& e) {
        lastError = e.what();
        return nullptr;
    }
}


/** The map the preview draws, a row per line (see ct_web_render) */
CT_WEB const char* ct_web_preview_grid(Result* r) {
    r->text.clear();
    for (const std::string& row : ct::previewGrid(r->set))
        r->text += row + "\n";
    return r->text.c_str();
}


/**
 * Draws a map: rows of terrain digits separated by newlines (map points for corner sets, cells
 * for blob and path sets). Its size is ct_web_map_width and ct_web_map_height.
 *
 * @return RGBA pixels, or null (see ct_web_error)
 */
CT_WEB const uint8_t* ct_web_render(Result* r, const char* grid, int frame) {
    try {
        const ct::LevelGrid level = ct::parseLevel(grid ? grid : "");
        for (const std::string& row : level)
            for (char c : row)
                if (ct::levelTerrain(c) >= r->set.terrains)
                    throw std::invalid_argument("The map has a terrain this set lacks");
        r->map = rgba(ct::renderMap(r->set, level, std::clamp(frame, 0, r->set.frames - 1)));
        return r->map.pixels.data();
    } catch (const std::exception& e) {
        lastError = e.what();
        return nullptr;
    }
}

CT_WEB int ct_web_map_width(const Result* r) { return r->map.width; }
CT_WEB int ct_web_map_height(const Result* r) { return r->map.height; }


/** Sets the level that level files hold (rows of digits, as for ct_web_render; "" for the preview's map) */
CT_WEB int ct_web_set_level(Result* r, const char* grid) {
    try {
        r->level = grid && *grid ? ct::parseLevel(grid) : ct::LevelGrid();
        for (const std::string& row : r->level)
            for (char c : row)
                if (ct::levelTerrain(c) >= r->set.terrains)
                    throw std::invalid_argument("The map has a terrain this set lacks");
        return 1;
    } catch (const std::exception& e) {
        r->level.clear();
        lastError = e.what();
        return 0;
    }
}


CT_WEB void ct_web_free(Result* result) {
    delete result;
}

CT_WEB int ct_web_sheet_width(const Result* r) { return r->sheet.width; }
CT_WEB int ct_web_sheet_height(const Result* r) { return r->sheet.height; }
CT_WEB const uint8_t* ct_web_sheet_pixels(const Result* r) { return r->sheet.pixels.data(); }
/** The normal map sheet (same size as the sheet), made when first asked for */
CT_WEB const uint8_t* ct_web_normal_pixels(Result* r) {
    try {
        if (r->normal.empty())
            r->normal = rgba(ct::composeSheet(r->set, r->layout, ct::NORMAL_LAYER, r->padding));
        return r->normal.pixels.data();
    } catch (const std::exception& e) {
        lastError = e.what();
        return nullptr;
    }
}

CT_WEB int ct_web_preview_width(const Result* r) { return r->preview.width; }
CT_WEB int ct_web_preview_height(const Result* r) { return r->preview.height; }
CT_WEB const uint8_t* ct_web_preview_pixels(const Result* r) { return r->preview.pixels.data(); }


/** The weight mask sheet, as RGBA (weights in red, green, blue and alpha), made when first asked for */
CT_WEB const uint8_t* ct_web_mask_pixels(Result* r) {
    try {
        if (r->mask.empty()) {
            if (r->set.terrains > 5)
                throw std::invalid_argument("The weight mask holds up to five terrains");
            const ct::Image mask = ct::composeSheet(r->set, r->layout, ct::MASK_LAYER, r->padding);
            r->mask = ct::Image(mask.width, mask.height, 4, 8);
            for (int y = 0; y < mask.height; ++y)
                for (int x = 0; x < mask.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        r->mask.at(x, y)[c] = c < mask.channels ? (uint8_t)(mask.sample(x, y, c) * 255 / mask.maxValue())
                                                                : (c == 3 ? 255 : 0);
        }
        return r->mask.pixels.data();
    } catch (const std::exception& e) {
        lastError = e.what();
        return nullptr;
    }
}


/**
 * An engine file for the sheet saved as `image`: "tiled", "godot", "gamemaker", "json", "gml",
 * "gml1", "gdscript", "godot-shader", "glsl", or the GameMaker shader shd_<name> as
 * "gm-shader-vsh", "gm-shader-fsh" and "gm-shader-setup", "ldtk" (with the level), or "unity":
 * (with the normal-map setting, the Godot tile set of the colour sheet lights with <name>_normal.png)
 * several files, each its name, '\x1f' and its text, followed by '\x1e'. The level (see
 * ct_web_set_level) as "tmx" (for the Tiled tile set <name>.tsx), "tscn" (for <name>.tres),
 * "gml-level", "gml1-level" or "level" (text). The shaders draw with the mask sheet: give its
 * name as `image` for a Godot tile set that uses it.
 *
 * @return the text, or null if this set cannot have that file (see ct_web_error)
 */
CT_WEB const char* ct_web_export(Result* r, const char* kind, const char* image) {
    try {
        ct::ExportInfo info;
        info.image = image;
        info.name = image;
        const size_t dot = info.name.rfind('.');
        if (dot != std::string::npos)
            info.name.erase(dot);
        info.imageWidth = r->sheet.width;
        info.imageHeight = r->sheet.height;
        info.terrainNames = r->names;
        info.padding = r->padding;
        info.frameRate = r->frameRate;
        const std::string k = kind;
        checkExport(*r, k);
        const ct::LevelGrid level = r->level.empty() ? ct::previewGrid(r->set) : r->level;
        if (k == "tiled")
            r->text = ct::tiledTileset(r->set, r->layout, info);
        else if (k == "godot") {
            // With a normal map, the colour sheet's tile set lights with <name>_normal.png
            const bool maskSheet = info.name.size() >= 5 && info.name.compare(info.name.size() - 5, 5, "_mask") == 0;
            if (r->normalMap > 0.0 && !maskSheet)
                info.normalImage = info.name + "_normal.png";
            r->text = ct::godotTileset(r->set, r->layout, info);
        }
        else if (k == "gamemaker")
            r->text = ct::gameMakerAutoTile(r->set, r->layout, info);
        else if (k == "json")
            r->text = ct::sheetJson(r->set, r->layout, info);
        else if (k == "gml")
            r->text = ct::gmlScript(r->set, r->layout, info.name, info);
        else if (k == "gml1")
            r->text = ct::gml1Script(r->set, r->layout, info.name + "_gm1", info.padding);  // saved as <name>_gm1.gml
        else if (k == "gdscript")
            r->text = ct::godotScript(r->set, r->layout, info);
        else if (k == "godot-shader")
            r->text = ct::godotShader(r->set, info);
        else if (k == "glsl")
            r->text = ct::glslShader(r->set, info);
        else if (k == "ldtk")
            r->text = ct::ldtkProject(r->set, r->layout, info, &level);
        else if (k == "tmx")
            r->text = ct::tiledMap(r->set, r->layout, info, level, info.name + ".tsx");
        else if (k == "tscn")
            r->text = ct::godotScene(r->set, r->layout, info, level, info.name + ".tres");
        else if (k == "gml-level")
            r->text = ct::gmlLevel(level, info.name + "_level", false);
        else if (k == "gml1-level")
            r->text = ct::gmlLevel(level, info.name + "_level_gm1", true);
        else if (k == "level")
            r->text = ct::levelText(level);
        else if (k == "unity") {
            // Several files: name, unit separator, text, record separator, ...
            r->text.clear();
            for (const ct::ExportFile& file : ct::unityRuleTiles(r->set, r->layout, info))
                r->text += file.path + "\x1f" + file.text + "\x1e";
        } else if (k == "gm-shader-vsh" || k == "gm-shader-fsh" || k == "gm-shader-setup") {
            const ct::GameMakerShader shader = ct::gameMakerShader(r->set, info, "shd_" + info.name);
            r->text = k == "gm-shader-vsh" ? shader.vertex : k == "gm-shader-fsh" ? shader.fragment : shader.setup;
        }
        else
            throw std::invalid_argument("Unknown file kind " + k);
        return r->text.c_str();
    } catch (const std::exception& e) {
        lastError = e.what();
        return nullptr;
    }
}

/**
 * A package as zip bytes (length: ct_web_bytes_length): "gamemaker" (a .yymps local package) or
 * "godot" (a Godot project), for the sheet saved as `image`, with the level
 *
 * @return the bytes, or null (see ct_web_error)
 */
CT_WEB const char* ct_web_package(Result* r, const char* kind, const char* image) {
    try {
        ct::ExportInfo info;
        info.image = image;
        info.name = image;
        const size_t dot = info.name.rfind('.');
        if (dot != std::string::npos)
            info.name.erase(dot);
        info.imageWidth = r->sheet.width;
        info.imageHeight = r->sheet.height;
        info.terrainNames = r->names;
        info.padding = r->padding;
        info.frameRate = r->frameRate;
        const std::string k = kind;
        const ct::LevelGrid level = r->level.empty() ? ct::previewGrid(r->set) : r->level;
        const ct::Image sheet = ct::composeSheet(r->set, r->layout, 0, r->padding);
        if (k == "gamemaker")
            r->text = ct::zipArchive(ct::gameMakerPackage(r->set, r->layout, info, sheet, &level));
        else if (k == "godot")
            r->text = ct::zipArchive(ct::godotProject(r->set, r->layout, info, sheet, level));
        else
            throw std::invalid_argument("Unknown package " + k);
        return r->text.data();
    } catch (const std::exception& e) {
        lastError = e.what();
        return nullptr;
    }
}

CT_WEB int ct_web_bytes_length(const Result* r) { return (int)r->text.size(); }

} // extern "C"

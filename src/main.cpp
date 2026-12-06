/**
 * @file main.cpp
 *
 * Entry point of the connected textures program
 */
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <thread>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Check.h"
#include "Cli.h"
#include "Export.h"
#include "Hex.h"
#include "Level.h"
#include "Package.h"
#include "Palette.h"
#include "Scripts.h"
#include "Image.h"
#include "Settings.h"
#include "TileGradient.h"
#include "TileSet.h"
#include "Version.h"

namespace fs = std::filesystem;

namespace {

constexpr int EXIT_RUNTIME_ERROR = 1;
constexpr int EXIT_USAGE_ERROR = 2;


/** path with text added before its extension: out.png -> out_02.png */
fs::path appendToStem(const fs::path& path, const std::string& text) {
    fs::path result = path;
    result.replace_filename(path.stem().string() + text + path.extension().string());
    return result;
}


/** The path for one of count variants; unchanged when there is only one */
fs::path withSuffix(const fs::path& path, int variant, int count) {
    return count == 1 ? path : appendToStem(path, "_" + std::to_string(variant));
}


void checkSize(const ct::Image& image, int width, int height, const std::string& what) {
    if (image.width != width || image.height != height) {
        throw std::runtime_error(what + " must be " + std::to_string(width) + "x" + std::to_string(height) +
                                 ", the size of the textures, not " + std::to_string(image.width) + "x" +
                                 std::to_string(image.height));
    }
}


/**
 * Loads images that are blended together, converting all to the largest channel count and bit
 * depth (or the given depth). "none" gives an empty image, a transparent terrain.
 */
std::vector<ct::Image> loadImages(const std::vector<fs::path>& paths, int depthOverride, const std::string& what) {
    int channels = 0, depth = 0;
    for (const fs::path& path : paths) {
        if (path == "none")
            continue;
        const ct::ImageInfo info = ct::probeImage(path);
        channels = std::max(channels, info.channels);
        depth = std::max(depth, info.depth);
    }
    if (channels == 0)
        throw std::runtime_error(what + " cannot all be \"none\"");
    if (depthOverride != 0)
        depth = depthOverride;
    std::vector<ct::Image> images;
    const ct::Image* first = nullptr;
    for (const fs::path& path : paths) {
        images.push_back(path == "none" ? ct::Image() : ct::loadImage(path, channels, depth));
    }
    for (const ct::Image& image : images) {
        if (image.empty())
            continue;
        if (!first)
            first = &image;
        else if (image.width != first->width || image.height != first->height)
            throw std::runtime_error(what + " must be the same size (" + std::to_string(first->width) + "x" +
                                     std::to_string(first->height) + " vs " + std::to_string(image.width) + "x" +
                                     std::to_string(image.height) + ")");
    }
    return images;
}


uint64_t randomSeed() {
    std::random_device device;
    return ((uint64_t)device() << 32) ^ device();
}


std::string lowerCase(std::string text) {
    for (char& c : text)
        c = (char)std::tolower((unsigned char)c);
    return text;
}


void writeText(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    if (!out)
        throw std::runtime_error("Could not write " + path.string());
    std::cout << "Wrote " << path.string() << std::endl;
}


/** Writes the engine and editor files that were asked for, for one sheet */
void writeExports(const ct::CliOptions& options, const ct::TileSet& set, int sheet, const fs::path& output,
                  const std::vector<std::string>& terrainNames, double frameRate, int padding,
                  const ct::Image& colorSheet, const ct::LevelGrid* level, const fs::path& normalSheet) {
    ct::ExportInfo info;
    info.name = output.stem().string();
    info.terrainNames = terrainNames;
    info.frameRate = frameRate;
    info.padding = padding;
    const ct::ImageInfo image = ct::probeImage(output);
    info.imageWidth = image.width;
    info.imageHeight = image.height;

    auto target = [&](const fs::path& path) {
        fs::path file = withSuffix(path, sheet, options.count);
        info.image = ct::relativeImagePath(file, output);
        return file;
    };
    if (!options.tiled.empty()) {
        fs::path file = target(options.tiled);
        writeText(file, ct::tiledTileset(set, options.layout, info));
    }
    if (!options.godot.empty()) {
        fs::path file = target(options.godot);
        if (!normalSheet.empty())
            info.normalImage = ct::relativeImagePath(file, normalSheet);
        writeText(file, ct::godotTileset(set, options.layout, info));
        info.normalImage.clear();
    }
    if (!options.gameMaker.empty()) {
        fs::path file = target(options.gameMaker);
        info.image = output.filename().string();
        writeText(file, ct::gameMakerAutoTile(set, options.layout, info));
    }
    if (!options.gml.empty()) {
        fs::path file = target(options.gml);
        writeText(file, ct::gmlScript(set, options.layout, file.stem().string(), info));
    }
    if (!options.gml1.empty()) {
        fs::path file = target(options.gml1);
        writeText(file, ct::gml1Script(set, options.layout, file.stem().string(), padding));
    }
    if (!options.gdscript.empty()) {
        fs::path file = target(options.gdscript);
        writeText(file, ct::godotScript(set, options.layout, info));
    }
    if (!options.json.empty()) {
        fs::path file = target(options.json);
        writeText(file, ct::sheetJson(set, options.layout, info));
    }
    if (!options.ldtk.empty()) {
        fs::path file = target(options.ldtk);
        writeText(file, ct::ldtkProject(set, options.layout, info, level));
    }
    if (options.unity) {
        // Unity keeps import settings beside the image, and the rule tiles go with it
        info.image = output.filename().string();
        for (const ct::ExportFile& file : ct::unityRuleTiles(set, options.layout, info))
            writeText(output.parent_path() / file.path, file.text);
    }

    // The level, for engines and editors
    for (const fs::path& path : options.levelOut) {
        const fs::path file = withSuffix(path, sheet, options.count);
        const std::string extension = lowerCase(file.extension().string());
        if (extension == ".tmx") {
            const fs::path tileset = withSuffix(options.tiled, sheet, options.count);
            writeText(file, ct::tiledMap(set, options.layout, info, *level, ct::relativeImagePath(file, tileset)));
        } else if (extension == ".tscn") {
            const fs::path tres = withSuffix(options.godot, sheet, options.count);
            writeText(file, ct::godotScene(set, options.layout, info, *level, ct::relativeImagePath(file, tres)));
        } else if (extension == ".gml") {
            const std::string name = file.stem().string();
            const bool gm1 = name.size() > 4 && name.compare(name.size() - 4, 4, "_gm1") == 0;
            writeText(file, ct::gmlLevel(*level, name, gm1));
        } else if (extension == ".png") {
            ct::savePng(ct::renderMap(set, *level), file);
            std::cout << "Wrote " << file.string() << std::endl;
        } else {
            writeText(file, ct::levelText(*level));
        }
    }
    if (!options.gameMakerPackage.empty()) {
        const fs::path file = withSuffix(options.gameMakerPackage, sheet, options.count);
        writeText(file, ct::zipArchive(ct::gameMakerPackage(set, options.layout, info, colorSheet, level)));
    }
    if (!options.godotProject.empty()) {
        const fs::path folder = withSuffix(options.godotProject, sheet, options.count);
        fs::create_directories(folder);
        const ct::LevelGrid shown = level ? *level : ct::previewGrid(set);
        for (const ct::PackageFile& file : ct::godotProject(set, options.layout, info, colorSheet, shown)) {
            if (file.image.empty()) {
                writeText(folder / file.path, file.text);
            } else {
                ct::savePng(file.image, folder / file.path);
                std::cout << "Wrote " << (folder / file.path).string() << std::endl;
            }
        }
    }

    // Runtime shaders, and a Godot tile set for the mask sheet they draw with
    const fs::path mask = appendToStem(output, "_mask");
    if (!options.godotShader.empty()) {
        fs::path file = target(options.godotShader);
        writeText(file, ct::godotShader(set, info));
        if (!options.godot.empty()) {
            fs::path tres = appendToStem(withSuffix(options.godot, sheet, options.count), "_mask");
            info.image = ct::relativeImagePath(tres, mask);
            writeText(tres, ct::godotTileset(set, options.layout, info));
        }
    }
    if (!options.gmShader.empty()) {
        fs::path base = withSuffix(options.gmShader, sheet, options.count);
        base.replace_extension();
        const ct::GameMakerShader shader = ct::gameMakerShader(set, info, base.filename().string());
        writeText(fs::path(base).concat(".vsh"), shader.vertex);
        writeText(fs::path(base).concat(".fsh"), shader.fragment);
        writeText(fs::path(base).concat("_setup.gml"), shader.setup);
    }
    if (!options.glsl.empty()) {
        fs::path file = target(options.glsl);
        writeText(file, ct::glslShader(set, info));
    }
}


/** Names for the terrains of the given textures: file names, made unique */
std::vector<std::string> terrainNames(const std::vector<fs::path>& paths) {
    std::vector<std::string> names;
    for (const fs::path& path : paths)
        names.push_back(path == "none" ? "empty" : path.stem().string());
    for (size_t i = 0; i < names.size(); ++i) {
        bool repeated = std::count(names.begin(), names.end(), names[i]) > 1;
        if (repeated) {
            std::string base = names[i];
            for (size_t j = i, k = 1; j < names.size(); ++j)
                if (names[j] == base)
                    names[j] = base + " (" + std::to_string(k++) + ")";
        }
    }
    return names;
}


/** The settings file a run reads: the one given, or ./settings.txt if there is one */
fs::path settingsFileOf(const ct::CliOptions& options) {
    if (!options.settingsFile.empty())
        return options.settingsFile;
    return fs::exists("settings.txt") ? fs::path("settings.txt") : fs::path();
}


/**
 * Generates what one command line asks for
 *
 * @param sheets receives the colour sheets written
 */
void generateHex(const ct::CliOptions& options, const ct::Settings& settings, const std::vector<ct::Image>& terrains,
                 const std::vector<fs::path>& terrainPaths, const ct::LevelGrid* level);


void generate(ct::CliOptions options, std::vector<fs::path>& sheets) {
    // Settings: defaults, then the settings file, then command-line options
    ct::Settings settings;
    fs::path settingsFile = options.settingsFile;
    if (settingsFile.empty() && fs::exists("settings.txt")) {
        settingsFile = "settings.txt";
        std::cout << "Using settings from ./settings.txt" << std::endl;
    }
    if (!settingsFile.empty())
        ct::loadSettingsFile(settings, settingsFile);
    for (const auto& [key, value] : options.settings) {
        try {
            ct::applySetting(settings, key, value);
        } catch (const std::invalid_argument& e) {
            throw ct::UsageError(e.what());
        }
    }

    if (!options.writeSettings.empty()) {
        ct::writeSettingsFile(settings, options.writeSettings);
        std::cout << "Wrote settings to " << options.writeSettings.string() << std::endl;
        if (options.top.empty() && options.bottom.empty() && options.output.empty() && options.terrains.empty())
            return;
    }

    // Terrains, lowest first
    std::vector<fs::path> terrainPaths;
    if (!options.terrains.empty()) {
        if (!options.top.empty() || !options.bottom.empty())
            throw ct::UsageError("Give the textures either with -t and -b or with --terrain, not both");
        if (options.terrains.size() < 2 || options.terrains.size() > 8)
            throw ct::UsageError("--terrain needs two to eight terrains");
        terrainPaths = options.terrains;
    } else {
        if (options.top.empty() || options.bottom.empty() || options.output.empty())
            throw ct::UsageError("-t, -b and -o are all required");
        terrainPaths = {options.bottom, options.top};
    }
    if (options.output.empty())
        throw ct::UsageError("-o is required");
    const int terrainCount = (int)terrainPaths.size();

    // A bare file name has an empty parent path, meaning the current directory
    fs::path outDir = options.output.parent_path();
    if (!outDir.empty() && !fs::is_directory(outDir))
        throw std::runtime_error("Output directory " + outDir.string() + " does not exist");

    // Load the textures with the largest channel count and bit depth, so a grey, opaque or 8-bit
    // texture is converted instead of another texture losing its colour, alpha or precision
    ct::TileSetInputs inputs;
    inputs.terrains = loadImages(terrainPaths, options.depth, "The textures");
    int width = 0, height = 0;
    for (const ct::Image& terrain : inputs.terrains) {
        if (!terrain.empty()) {
            width = terrain.width;
            height = terrain.height;
            break;
        }
    }
    // Textures that do not tile are cross-faded at their edges first (tileable = band width)
    const int tileableBand = width > 0 ? (int)std::lround(settings.tileable.fraction(std::min(width, height)) *
                                                          std::min(width, height)) : 0;
    for (ct::Image& terrain : inputs.terrains)
        terrain = ct::makeTileable(terrain, tileableBand);

    for (const ct::MapOption& map : options.maps) {
        if ((int)map.paths.size() != terrainCount)
            throw ct::UsageError("--map " + map.name + " needs " + std::to_string(terrainCount) + " images, " +
                                 (options.terrains.empty() ? "top and bottom" : "one per terrain"));
        ct::MapLayer layer;
        layer.name = map.name;
        layer.kind = map.kind ? *map.kind
                              : (map.name.find("normal") != std::string::npos ? ct::MapKind::Normal : ct::MapKind::Data);
        std::vector<fs::path> paths = map.paths;
        if (options.terrains.empty())
            std::reverse(paths.begin(), paths.end()); // given as top, bottom
        for (const fs::path& path : paths)
            if (path == "none")
                throw ct::UsageError("--map images cannot be \"none\"");
        layer.images = loadImages(paths, options.depth, "The " + map.name + " maps");
        checkSize(layer.images[0], width, height, "The " + map.name + " maps");
        for (ct::Image& image : layer.images)
            image = ct::makeTileable(image, tileableBand);
        inputs.maps.push_back(std::move(layer));
    }

    std::vector<fs::path> heightPaths = options.heights;
    if (!options.topHeight.empty() || !options.bottomHeight.empty()) {
        if (options.topHeight.empty() || options.bottomHeight.empty())
            throw ct::UsageError("--top-height and --bottom-height must be given together");
        if (!options.terrains.empty() || !heightPaths.empty())
            throw ct::UsageError("With --terrain, give height maps with --heights");
        heightPaths = {options.bottomHeight, options.topHeight};
    }
    if (!heightPaths.empty()) {
        if ((int)heightPaths.size() != terrainCount)
            throw ct::UsageError("--heights needs one height map per terrain");
        for (const fs::path& path : heightPaths) {
            if (path == "none") {
                inputs.heights.emplace_back();
                continue;
            }
            ct::Image image = ct::loadImage(path, 1, 16);
            checkSize(image, width, height, "The height map " + path.string());
            image = ct::makeTileable(image, tileableBand);
            inputs.heights.push_back(ct::heightMap(image));
        }
        if (settings.height <= 0.0)
            std::cerr << "Warning: height maps are only used with --height above 0" << std::endl;
    }

    std::vector<std::string> warnings;
    ct::GradientParams params = ct::resolveSettings(settings, width, height, warnings);
    const ct::LayoutInfo& layout = ct::layoutInfo(options.layout);
    if (layout.kind != ct::TileKind::Corner) {
        if (width % 2 != 0 || height % 2 != 0)
            throw std::runtime_error(std::string("The ") + layout.name + " layout needs an even tile width and height");
        // Blob tiles are built from quarter tiles, where the blend must fit around the seam too
        ct::GradientParams quarter = ct::quarterParams(params);
        const double requested = quarter.blend;
        ct::validateParams(quarter);
        if (quarter.blend < requested) {
            std::ostringstream message;
            message.precision(3);
            message << "blend " << params.blend << " is too wide for blob tiles with seam " << params.seam << "; using "
                    << quarter.blend / 2.0;
            warnings.push_back(message.str());
        }
    }
    if (options.layout == ct::Layout::RpgMaker && !(width == height && (width == 48 || width == 32)))
        warnings.push_back("RPG Maker MV and MZ use 48x48 tiles, VX and VX Ace 32x32; these are " +
                           std::to_string(width) + "x" + std::to_string(height));
    if (options.layout == ct::Layout::RpgMakerXp && !(width == 32 && height == 32))
        warnings.push_back("RPG Maker XP uses 32x32 tiles; these are " + std::to_string(width) + "x" +
                           std::to_string(height));
    if (settings.dither == ct::Dither::Ordered && (width % 8 != 0 || height % 8 != 0))
        warnings.push_back("ordered dithering only lines up across tiles when the tile size is a multiple of 8");
    for (const std::string& warning : warnings)
        std::cerr << "Warning: " << warning << std::endl;

    if (!options.preview.empty()) {
        fs::path previewDir = options.preview.parent_path();
        if (!previewDir.empty() && !fs::is_directory(previewDir))
            throw std::runtime_error("Preview directory " + previewDir.string() + " does not exist");
    }

    const std::string layoutName = layout.name;
    if (options.variants > 1 && !layout.variants)
        throw ct::UsageError("The " + layoutName + " layout cannot hold several variants");
    if (settings.frames > 1 && !layout.frames)
        throw ct::UsageError("The " + layoutName + " layout cannot hold animation frames");
    if (terrainCount > 2 && !layout.terrains)
        throw ct::UsageError("The " + layoutName + " layout holds two terrains only");
    if (settings.crossings > 1 && !layout.crossings)
        throw ct::UsageError("The " + layoutName + " layout cannot hold several crossings per edge; use dual");
    if (!options.gameMaker.empty() && options.layout != ct::Layout::GameMaker && options.layout != ct::Layout::GameMaker16)
        throw ct::UsageError("--gamemaker needs --layout gamemaker or gamemaker16");
    const bool rpgMaker = options.layout == ct::Layout::RpgMaker || options.layout == ct::Layout::RpgMakerXp;
    if ((!options.gml.empty() || !options.gml1.empty() || !options.gdscript.empty()) && rpgMaker)
        throw ct::UsageError("RPG Maker layouts are placed by RPG Maker itself, not by scripts");
    if (!options.gdscript.empty() && layout.kind != ct::TileKind::Corner)
        throw ct::UsageError("--gdscript is for corner layouts (dual, legacy, gamemaker16); blob and path layouts "
                             "use Godot's terrains");
    if (!options.gml1.empty() && (settings.frames > 1 || (layout.kind != ct::TileKind::Corner && terrainCount > 2)))
        throw ct::UsageError("--gml1 places still tiles, and blob and path tiles of two terrains only");
    if (settings.follow > 0.0 && layout.kind != ct::TileKind::Corner)
        throw ct::UsageError("--follow needs a corner layout (dual, legacy or gamemaker16)");
    if (!options.gml1.empty() && layout.kind != ct::TileKind::Corner && options.variants > 1)
        throw ct::UsageError("--gml1 places blob and path tiles of a single variant");
    if (settings.padding > 0 && (options.layout == ct::Layout::RpgMaker || options.layout == ct::Layout::RpgMakerXp))
        throw ct::UsageError("RPG Maker autotiles cannot have padding");
    if ((options.unity || !options.ldtk.empty()) && (rpgMaker || options.isometric))
        throw ct::UsageError("--unity and --ldtk are for square tiles in layouts other than RPG Maker's");
    if (options.unity && layout.kind == ct::TileKind::Corner && terrainCount > 2)
        throw ct::UsageError("--unity with a corner layout needs two terrains (Unity rule tiles only tell their own "
                             "cells from others); use --layout blob or paths for more");
    if (!options.ldtk.empty() && layout.kind != ct::TileKind::Corner && terrainCount > 2)
        throw ct::UsageError("--ldtk with blob and path layouts needs two terrains; use --layout dual for more");
    if (!options.ldtk.empty() && width != height)
        throw ct::UsageError("--ldtk needs square tiles");
    // The level, and what it is written as
    std::optional<ct::LevelGrid> level;
    if (!options.level.empty()) {
        std::ifstream in(options.level, std::ios::binary);
        if (!in)
            throw std::runtime_error("Could not read the level " + options.level.string());
        std::ostringstream text;
        text << in.rdbuf();
        try {
            level = ct::parseLevel(text.str());
        } catch (const std::invalid_argument& e) {
            throw ct::UsageError(options.level.string() + ": " + e.what());
        }
        for (const std::string& row : *level)
            for (char c : row)
                if (ct::levelTerrain(c) >= terrainCount)
                    throw ct::UsageError(options.level.string() + ": terrain " + std::string(1, c) + " is not one of the " +
                                         std::to_string(terrainCount) + " given");
    }
    if (options.hex) {
        generateHex(options, settings, inputs.terrains, terrainPaths, level ? &*level : nullptr);
        return;
    }
    for (const fs::path& path : options.levelOut) {
        const std::string extension = lowerCase(path.extension().string());
        if (!level)
            throw ct::UsageError("--level-out needs --level");
        if (extension == ".tmx" && options.tiled.empty())
            throw ct::UsageError("--level-out " + path.string() + " (a Tiled map) needs --tiled for its tile set");
        if (extension == ".tscn" && options.godot.empty())
            throw ct::UsageError("--level-out " + path.string() + " (a Godot scene) needs --godot for its TileSet");
        if (extension != ".tmx" && extension != ".tscn" && extension != ".gml" && extension != ".png" &&
            extension != ".txt")
            throw ct::UsageError("--level-out writes .tmx, .tscn, .gml, .png or .txt files, not " + path.string());
        if (rpgMaker && extension != ".png" && extension != ".txt")
            throw ct::UsageError("RPG Maker builds its maps from the autotile itself; use another layout for levels");
    }
    if (!options.gameMakerPackage.empty() && (rpgMaker || options.isometric))
        throw ct::UsageError("--gamemaker-package is for square tiles in layouts other than RPG Maker's");
    if (!options.godotProject.empty() && rpgMaker)
        throw ct::UsageError("--godot-project needs a layout other than RPG Maker's");

    const bool shaders = !options.godotShader.empty() || !options.gmShader.empty() || !options.glsl.empty();
    if (options.isometric) {
        if (width != height)
            throw ct::UsageError("--isometric needs square tiles");
        if (layout.layout == ct::Layout::GameMaker || layout.layout == ct::Layout::GameMaker16 || rpgMaker)
            throw ct::UsageError("GameMaker and RPG Maker tile sets are square; use --isometric with dual, legacy, "
                                 "blob or paths");
        if (!options.gameMaker.empty() || !options.gml.empty() || !options.gml1.empty() || !options.gdscript.empty() ||
            shaders)
            throw ct::UsageError("--isometric works with --tiled, --godot and --json; the scripts and shaders are for "
                                 "square tiles");
    }
    if (shaders) {
        if (options.layout == ct::Layout::RpgMaker || options.layout == ct::Layout::RpgMakerXp)
            throw ct::UsageError("RPG Maker layouts are drawn by RPG Maker itself, not by shaders");
        options.mask = true; // the shaders draw with the mask sheet
        if (layout.kind != ct::TileKind::Corner && terrainCount > 2)
            throw ct::UsageError("Runtime shaders need corner tiles, or blob and path tiles of two terrains");
    }
    if (options.mask && terrainCount > 5)
        throw ct::UsageError("--mask holds up to five terrains");

    if (!options.palette.empty() && options.colors > 0)
        throw ct::UsageError("Give either --palette or --colors, not both");
    std::optional<ct::Palette> loadedPalette;
    if (!options.palette.empty())
        loadedPalette = ct::loadPalette(options.palette);

    ct::Image decorationTextures[2];
    if (!options.edgeTexture.empty())
        decorationTextures[0] = ct::loadImage(options.edgeTexture);
    if (!options.cliffTexture.empty())
        decorationTextures[1] = ct::loadImage(options.cliffTexture);
    if (!options.edgeTexture.empty() && !(settings.edgeWidth.value > 0.0))
        std::cerr << "Warning: --edge-texture is only used with --edge-width above 0" << std::endl;
    if (!options.cliffTexture.empty() && !(settings.cliff.value > 0.0))
        std::cerr << "Warning: --cliff-texture is only used with --cliff above 0" << std::endl;

    const uint64_t firstSeed = options.seed ? *options.seed : randomSeed();
    for (int sheet = 1; sheet <= options.count; ++sheet) {
        ct::TileSetOptions generation;
        generation.params = params;
        generation.seed = firstSeed + (uint64_t)(sheet - 1);
        generation.kind = layout.kind;
        generation.variants = options.variants;
        ct::applyTileSetSettings(settings, width, height, generation);
        generation.decoration.edgeTexture = decorationTextures[0];
        generation.decoration.cliffTexture = decorationTextures[1];
        generation.tileSeeds = options.tileSeeds;
        generation.isometric = options.isometric;
        generation.isoWidth = options.isoWidth;
        const ct::TileSet set = ct::generateTileSet(inputs, generation);

        const fs::path output = withSuffix(options.output, sheet, options.count);
        std::cout << "Seed " << generation.seed << std::endl;

        // Every layer: colour, extra maps, and the mask if asked for
        std::vector<std::pair<int, fs::path>> layers = {{0, output}};
        for (size_t m = 0; m < set.mapNames.size(); ++m)
            layers.emplace_back((int)m + 1, appendToStem(output, "_" + set.mapNames[m]));
        if (options.mask)
            layers.emplace_back(ct::MASK_LAYER, appendToStem(output, "_mask"));
        if (settings.normalMap > 0.0)
            layers.emplace_back(ct::NORMAL_LAYER, appendToStem(output, "_normal"));

        // Colours snapped to a palette, given or made from this sheet, are written as indexed PNGs
        const ct::Image colorSheet = ct::composeSheet(set, options.layout, 0, settings.padding);
        std::optional<ct::Palette> palette = loadedPalette;
        if (options.colors > 0)
            palette = ct::makePalette({&colorSheet}, options.colors);
        auto saveColor = [&](const ct::Image& image, const fs::path& path) {
            if (!palette) {
                ct::savePng(image, path);
                return;
            }
            const ct::Image indices = ct::paletteIndices(image, *palette);
            ct::saveIndexedPng(indices, *palette, path);
        };

        const std::vector<ct::SheetCell> cells = ct::sheetCells(set, options.layout);
        for (const auto& [layer, path] : layers) {
            if (layer == 0) {
                saveColor(colorSheet, path);
                sheets.push_back(path);
            }
            else
                ct::savePng(ct::composeSheet(set, options.layout, layer, settings.padding), path);
            std::cout << "Wrote " << path.string() << std::endl;
            if (!options.split)
                continue;
            const int digits = cells.size() > 1000 ? 4 : cells.size() > 100 ? 3 : 2;
            for (const ct::SheetCell& cell : cells) {
                if (cell.id == ct::NO_TILE)
                    continue;
                char suffix[16];
                std::snprintf(suffix, sizeof suffix, "_%0*d", digits, cell.index);
                const ct::Image tile = set.layerImage(cell.id, cell.variant, layer, cell.frame);
                if (layer == 0)
                    saveColor(tile, appendToStem(path, suffix));
                else
                    ct::savePng(tile, appendToStem(path, suffix));
            }
            std::cout << "Wrote each tile as " << appendToStem(path, "_<n>").string() << std::endl;
        }
        writeExports(options, set, sheet, output, terrainNames(terrainPaths), settings.frameRate, settings.padding,
                     colorSheet, level ? &*level : nullptr,
                     settings.normalMap > 0.0 ? appendToStem(output, "_normal") : fs::path());
        if (!options.preview.empty()) {
            fs::path preview = withSuffix(options.preview, sheet, options.count);
            saveColor(ct::renderPreview(set), preview);
            std::cout << "Wrote preview " << preview.string() << std::endl;
        }
    }
}


/** Every input file of a command line, for --watch */
std::vector<fs::path> inputFiles(const ct::CliOptions& options) {
    std::vector<fs::path> files = options.terrains;
    for (const fs::path& path : {options.top, options.bottom, options.topHeight, options.bottomHeight, options.edgeTexture,
                                 options.cliffTexture, options.palette, settingsFileOf(options)})
        files.push_back(path);
    for (const auto& map : options.maps)
        files.insert(files.end(), map.paths.begin(), map.paths.end());
    files.insert(files.end(), options.heights.begin(), options.heights.end());
    std::vector<fs::path> existing;
    for (const fs::path& path : files)
        if (!path.empty() && path != "none" && std::find(existing.begin(), existing.end(), path) == existing.end())
            existing.push_back(path);
    return existing;
}


/** Splits a manifest line into arguments: spaces separate them, quotes keep them together */
std::vector<std::string> splitArguments(const std::string& line) {
    std::vector<std::string> args;
    std::string current;
    bool inArgument = false;
    char quote = 0;
    for (char c : line) {
        if (quote) {
            if (c == quote)
                quote = 0;
            else
                current += c;
        } else if (c == '"' || c == '\'') {
            quote = c;
            inArgument = true;
        } else if (c == ' ' || c == '\t') {
            if (inArgument)
                args.push_back(current);
            current.clear();
            inArgument = false;
        } else if (c == '#' && !inArgument) {
            break;
        } else {
            current += c;
            inArgument = true;
        }
    }
    if (quote)
        throw ct::UsageError("Unclosed quote in \"" + line + "\"");
    if (inArgument)
        args.push_back(current);
    return args;
}


/** The command lines of a batch manifest: one per line, without comments and blank lines */
std::vector<ct::CliOptions> readManifest(const fs::path& manifest) {
    std::ifstream in(manifest);
    if (!in)
        throw std::runtime_error("Could not read batch manifest " + manifest.string());
    std::vector<ct::CliOptions> runs;
    std::string line;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        std::vector<std::string> args = splitArguments(line);
        if (args.empty())
            continue;
        args.insert(args.begin(), "ct");
        std::vector<char*> argv;
        for (std::string& arg : args)
            argv.push_back(arg.data());
        try {
            runs.push_back(ct::parseCommandLine((int)argv.size(), argv.data()));
        } catch (const ct::UsageError& e) {
            throw ct::UsageError(manifest.string() + ":" + std::to_string(number) + ": " + e.what());
        }
        if (runs.back().batch.string().size() || runs.back().watch || !runs.back().atlas.empty())
            throw ct::UsageError(manifest.string() + ":" + std::to_string(number) +
                                 ": --batch, --atlas and --watch belong on the command line, not in a manifest");
    }
    return runs;
}


/**
 * Packs sheets into one atlas image, in rows from the tallest down, and writes it with a JSON
 * index of where each sheet went
 */
void writeAtlas(const std::vector<fs::path>& sheets, const fs::path& atlasPath) {
    if (sheets.empty())
        throw std::runtime_error("No sheets to put in an atlas");
    std::vector<ct::Image> images;
    int channels = 1, depth = 8, widest = 0;
    long area = 0;
    for (const fs::path& sheet : sheets) {
        images.push_back(ct::loadImage(sheet));
        channels = std::max(channels, images.back().channels);
        depth = std::max(depth, images.back().depth);
        widest = std::max(widest, images.back().width);
        area += (long)images.back().width * images.back().height;
    }
    if (channels == 2)
        channels = 4; // grey with alpha next to colour sheets keeps its alpha
    const int width = std::max(widest, (int)std::ceil(std::sqrt((double)area)));
    std::vector<size_t> order(images.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return images[a].height > images[b].height; });
    std::vector<std::array<int, 2>> places(images.size());
    int x = 0, y = 0, shelf = 0;
    for (size_t i : order) {
        if (x + images[i].width > width) {
            x = 0;
            y += shelf;
            shelf = 0;
        }
        places[i] = {x, y};
        x += images[i].width;
        shelf = std::max(shelf, images[i].height);
    }
    ct::Image atlas(width, y + shelf, channels, depth);
    std::ostringstream json;
    json << "{\n  \"image\": \"" << atlasPath.filename().string() << "\",\n  \"width\": " << atlas.width
         << ",\n  \"height\": " << atlas.height << ",\n  \"sheets\": [\n";
    for (size_t i = 0; i < images.size(); ++i) {
        atlas.blit(ct::convertImage(images[i], channels, depth), places[i][0], places[i][1]);
        std::string name = ct::relativeImagePath(fs::absolute(atlasPath), sheets[i]);
        std::string escaped;
        for (char c : name)
            escaped += c == '"' || c == '\\' ? std::string("\\") + c : std::string(1, c);
        json << "    {\"sheet\": \"" << escaped << "\", \"x\": " << places[i][0] << ", \"y\": " << places[i][1]
             << ", \"width\": " << images[i].width << ", \"height\": " << images[i].height << "}"
             << (i + 1 < images.size() ? ",\n" : "\n");
    }
    json << "  ]\n}\n";
    ct::savePng(atlas, atlasPath);
    std::cout << "Wrote atlas " << atlasPath.string() << std::endl;
    fs::path index = atlasPath;
    index.replace_extension(".json");
    writeText(index, json.str());
}


/** The newest modification time of a set of files (missing files count as changes when they return) */
std::vector<fs::file_time_type> modificationTimes(const std::vector<fs::path>& files) {
    std::vector<fs::file_time_type> times;
    for (const fs::path& file : files) {
        std::error_code error;
        times.push_back(fs::last_write_time(file, error));
    }
    return times;
}


/** Runs the batch or the single command line, in the manifest's folder for batches */
void generateAll(const ct::CliOptions& options, const std::vector<ct::CliOptions>& runs, const fs::path& folder) {
    std::vector<fs::path> sheets;
    if (runs.empty()) {
        generate(options, sheets);
    } else {
        const fs::path start = fs::current_path();
        fs::current_path(folder);
        try {
            for (const ct::CliOptions& run : runs) {
                std::vector<fs::path> written;
                generate(run, written);
                for (const fs::path& sheet : written)
                    sheets.push_back(fs::absolute(sheet));
            }
        } catch (...) {
            fs::current_path(start);
            throw;
        }
        fs::current_path(start);
    }
    if (!options.atlas.empty())
        writeAtlas(sheets, options.atlas);
}


/** --layout hex: hexagonal tiles, with the sheet, preview, Godot TileSet, JSON and levels as text or PNG */
void generateHex(const ct::CliOptions& options, const ct::Settings& settings, const std::vector<ct::Image>& terrains,
                 const std::vector<fs::path>& terrainPaths, const ct::LevelGrid* level) {
    const bool others = !options.tiled.empty() || !options.gameMaker.empty() || !options.gml.empty() ||
                        !options.gml1.empty() || !options.gdscript.empty() || !options.godotShader.empty() ||
                        !options.gmShader.empty() || !options.glsl.empty() || options.unity || !options.ldtk.empty() ||
                        !options.gameMakerPackage.empty() || !options.godotProject.empty() || options.mask ||
                        options.split || !options.maps.empty() || options.isometric || !options.tileSeeds.empty() ||
                        !options.palette.empty() || options.colors > 0;
    if (others)
        throw ct::UsageError("Hexagonal tiles come with --preview, --godot, --json and --level-out (.txt or .png); "
                             "the other files and options are for square tiles");
    if (settings.frames > 1 || settings.crossings > 1 || settings.edgeWidth.value > 0.0 ||
        settings.shadeWidth.value > 0.0 || settings.cliff.value > 0.0 || settings.patches > 0 ||
        settings.normalMap > 0.0 || settings.dither != ct::Dither::None)
        throw ct::UsageError("Hexagonal tiles take blend, roughness, padding and tileable; not animation, crossings, "
                             "decorations, patches, dithering or normal maps");
    for (const fs::path& path : options.levelOut) {
        const std::string extension = lowerCase(path.extension().string());
        if (!level)
            throw ct::UsageError("--level-out needs --level");
        if (extension != ".txt" && extension != ".png")
            throw ct::UsageError("With hexagonal tiles, --level-out writes .txt or .png files, not " + path.string());
    }
    int width = 0;
    for (const ct::Image& t : terrains)
        if (!t.empty())
            width = t.width;
    const uint64_t firstSeed = options.seed ? *options.seed : randomSeed();
    for (int sheet = 1; sheet <= options.count; ++sheet) {
        ct::HexOptions hex;
        hex.blend = settings.blend.fraction(width);
        hex.roughness = settings.roughness;
        hex.variants = options.variants;
        hex.seed = firstSeed + (uint64_t)(sheet - 1);
        const ct::HexSet set = ct::generateHexSet(terrains, hex);
        std::cout << "Seed " << hex.seed << std::endl;
        const fs::path output = withSuffix(options.output, sheet, options.count);
        const ct::Image image = ct::composeHexSheet(set, settings.padding);
        ct::savePng(image, output);
        std::cout << "Wrote " << output.string() << std::endl;

        ct::ExportInfo info;
        info.name = output.stem().string();
        info.terrainNames = terrainNames(terrainPaths);
        info.padding = settings.padding;
        info.imageWidth = image.width;
        info.imageHeight = image.height;
        if (!options.godot.empty()) {
            const fs::path file = withSuffix(options.godot, sheet, options.count);
            info.image = ct::relativeImagePath(file, output);
            writeText(file, ct::godotHexTileset(set, info));
        }
        if (!options.json.empty()) {
            const fs::path file = withSuffix(options.json, sheet, options.count);
            info.image = ct::relativeImagePath(file, output);
            writeText(file, ct::hexJson(set, info));
        }
        for (const fs::path& path : options.levelOut) {
            const fs::path file = withSuffix(path, sheet, options.count);
            if (lowerCase(path.extension().string()) == ".png") {
                ct::savePng(ct::renderHexMap(set, *level), file);
                std::cout << "Wrote " << file.string() << std::endl;
            } else {
                writeText(file, ct::levelText(*level));
            }
        }
        if (!options.preview.empty()) {
            const fs::path preview = withSuffix(options.preview, sheet, options.count);
            ct::savePng(ct::renderHexMap(set, level ? *level : ct::hexPreviewGrid(set)), preview);
            std::cout << "Wrote preview " << preview.string() << std::endl;
        }
    }
}


/** --check: compares the tiles of a sheet where they touch; 1 if some do not join */
int checkSheetFile(const fs::path& jsonPath) {
    std::ifstream in(jsonPath, std::ios::binary);
    if (!in)
        throw std::runtime_error("Could not read " + jsonPath.string());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const ct::SheetDescription description = ct::parseSheetDescription(text);
    if (description.image.empty())
        throw std::runtime_error("The sheet description does not name its image");
    const fs::path image = jsonPath.parent_path() / fs::u8path(description.image);
    const ct::CheckReport report = ct::checkSheet(ct::loadImage(image), description);
    std::cout << "Checked " << report.pairs << " pairs of tiles in " << image.string()
              << " that can lie side by side" << std::endl;
    if (report.problems.empty()) {
        std::cout << "Every pair joins." << std::endl;
        return 0;
    }
    std::cout << report.problems.size() << (report.problems.size() == 1 ? " pair does" : " pairs do")
              << " not join, the worst first:" << std::endl;
    const size_t shown = std::min<size_t>(report.problems.size(), 20);
    for (size_t i = 0; i < shown; ++i) {
        const ct::SeamProblem& p = report.problems[i];
        std::cout << "  tile " << p.first->index << " (at " << p.first->x << "," << p.first->y << ") with tile "
                  << p.second->index << " (at " << p.second->x << "," << p.second->y << ") "
                  << (p.across ? "to its right" : "below it") << ": " << std::lround(p.share * 100)
                  << "% of the edge jumps, by " << std::lround(p.step) << " on average where "
                  << std::lround(p.expected) << " is usual" << std::endl;
    }
    if (shown < report.problems.size())
        std::cout << "  and " << report.problems.size() - shown << " more" << std::endl;
    // The tiles in the most failing pairs are the likeliest to have been changed
    std::map<int, int> count;
    for (const ct::SeamProblem& p : report.problems) {
        ++count[p.first->index];
        if (p.second->index != p.first->index)
            ++count[p.second->index];
    }
    std::vector<std::pair<int, int>> blame(count.begin(), count.end());
    std::stable_sort(blame.begin(), blame.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::cout << "Most to blame:";
    for (size_t i = 0; i < std::min<size_t>(blame.size(), 5); ++i)
        std::cout << (i ? "," : "") << " tile " << blame[i].first << " (in " << blame[i].second << ")";
    std::cout << std::endl;
    return 1;
}


int run(int argc, char* argv[]) {
    ct::CliOptions options = ct::parseCommandLine(argc, argv);
    if (options.help) {
        ct::printUsage(std::cout);
        return 0;
    }
    if (options.version) {
        std::cout << "ct " << ct::version() << std::endl;
        return 0;
    }
    if (!options.check.empty())
        return checkSheetFile(options.check);
    std::vector<ct::CliOptions> runs;
    fs::path folder;
    if (!options.batch.empty()) {
        runs = readManifest(options.batch);
        folder = fs::absolute(options.batch).parent_path();
        if (runs.empty())
            throw ct::UsageError("The batch manifest " + options.batch.string() + " has no command lines");
    } else if (!options.atlas.empty()) {
        throw ct::UsageError("--atlas needs --batch");
    }
    if (!options.watch) {
        generateAll(options, runs, folder);
        return 0;
    }

    // Watch: generate again whenever an input changes, until interrupted
    std::vector<fs::path> files;
    if (runs.empty()) {
        files = inputFiles(options);
    } else {
        files.push_back(options.batch);
        for (const ct::CliOptions& run : runs)
            for (const fs::path& file : inputFiles(run))
                files.push_back(file.is_absolute() ? file : folder / file);
    }
    std::vector<fs::file_time_type> times = modificationTimes(files);
    // Keep the seeds, so only the changed inputs change the tiles
    std::vector<uint64_t> seeds;
    auto keepSeeds = [&]() {
        if (runs.empty() && !options.seed)
            options.seed = randomSeed();
        for (size_t i = 0; i < runs.size(); ++i) {
            if (i >= seeds.size())
                seeds.push_back(runs[i].seed ? *runs[i].seed : randomSeed());
            if (!runs[i].seed)
                runs[i].seed = seeds[i];
        }
    };
    keepSeeds();
    while (true) {
        try {
            generateAll(options, runs, folder);
        } catch (const ct::UsageError& e) {
            std::cerr << "Error: " << e.what() << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << std::endl;
        }
        std::cout << "Watching " << files.size() << " input files for changes (Ctrl+C to stop)" << std::endl;
        while (true) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            std::vector<fs::file_time_type> now = modificationTimes(files);
            if (now != times) {
                times = now;
                // Let editors finish writing
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                times = modificationTimes(files);
                break;
            }
        }
        if (!runs.empty()) {
            try {
                runs = readManifest(options.batch);
            } catch (const std::exception& e) {
                std::cerr << "Error: " << e.what() << std::endl;
            }
            keepSeeds();
        }
    }
}

} // namespace


int main(int argc, char* argv[]) {
    try {
        return run(argc, argv);
    } catch (const ct::UsageError& e) {
        std::cerr << "Error: " << e.what() << "\n\n";
        ct::printUsage(std::cerr);
        return EXIT_USAGE_ERROR;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return EXIT_RUNTIME_ERROR;
    }
}

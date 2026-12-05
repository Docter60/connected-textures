/**
 * @file main.cpp
 *
 * Entry point of the connected textures program
 */
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Cli.h"
#include "Export.h"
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
 * Loads two images that are blended together, converting both to the larger channel count and
 * bit depth (or the given depth)
 */
void loadPair(const fs::path& topPath, const fs::path& bottomPath, int depthOverride, ct::Image& top,
              ct::Image& bottom, const std::string& what) {
    const ct::ImageInfo topInfo = ct::probeImage(topPath), bottomInfo = ct::probeImage(bottomPath);
    const int channels = std::max(topInfo.channels, bottomInfo.channels);
    const int depth = depthOverride != 0 ? depthOverride : std::max(topInfo.depth, bottomInfo.depth);
    top = ct::loadImage(topPath, channels, depth);
    bottom = ct::loadImage(bottomPath, channels, depth);
    if (top.width != bottom.width || top.height != bottom.height) {
        throw std::runtime_error(what + " must be the same size (" + std::to_string(top.width) + "x" +
                                 std::to_string(top.height) + " vs " + std::to_string(bottom.width) + "x" +
                                 std::to_string(bottom.height) + ")");
    }
}


uint64_t randomSeed() {
    std::random_device device;
    return ((uint64_t)device() << 32) ^ device();
}


void writeText(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    if (!out)
        throw std::runtime_error("Could not write " + path.string());
    std::cout << "Wrote " << path.string() << std::endl;
}


/** Writes the engine and editor files that were asked for, for one sheet */
void writeExports(const ct::CliOptions& options, const ct::TileSet& set, int sheet, const fs::path& output) {
    ct::ExportInfo info;
    info.name = output.stem().string();
    info.topName = options.top.stem().string();
    info.bottomName = options.bottom.stem().string();
    if (info.topName == info.bottomName) {
        info.topName += " (top)";
        info.bottomName += " (bottom)";
    }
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
        writeText(file, ct::godotTileset(set, options.layout, info));
    }
    if (!options.gameMaker.empty()) {
        fs::path file = target(options.gameMaker);
        info.image = output.filename().string();
        writeText(file, ct::gameMakerAutoTile(set, options.layout, info));
    }
    if (!options.gml.empty()) {
        fs::path file = target(options.gml);
        writeText(file, ct::gml1Script(set, options.layout, file.stem().string()));
    }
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
        if (options.top.empty() && options.bottom.empty() && options.output.empty())
            return 0;
    }

    if (options.top.empty() || options.bottom.empty() || options.output.empty())
        throw ct::UsageError("-t, -b and -o are all required");

    // A bare file name has an empty parent path, meaning the current directory
    fs::path outDir = options.output.parent_path();
    if (!outDir.empty() && !fs::is_directory(outDir))
        throw std::runtime_error("Output directory " + outDir.string() + " does not exist");

    // Load both textures with the larger channel count and bit depth, so a grey, opaque or 8-bit
    // texture is converted instead of the other texture losing its colour, alpha or precision
    ct::TileSetInputs inputs;
    loadPair(options.top, options.bottom, options.depth, inputs.top, inputs.bottom, "Top and bottom images");
    const int width = inputs.top.width, height = inputs.top.height;

    for (const ct::MapOption& map : options.maps) {
        ct::MapPair pair;
        pair.name = map.name;
        pair.kind = map.kind ? *map.kind
                             : (map.name.find("normal") != std::string::npos ? ct::MapKind::Normal : ct::MapKind::Data);
        loadPair(map.top, map.bottom, options.depth, pair.top, pair.bottom, "The " + map.name + " maps");
        checkSize(pair.top, width, height, "The " + map.name + " maps");
        inputs.maps.push_back(std::move(pair));
    }
    if (!options.topHeight.empty() || !options.bottomHeight.empty()) {
        if (options.topHeight.empty() || options.bottomHeight.empty())
            throw ct::UsageError("--top-height and --bottom-height must be given together");
        ct::Image topHeight = ct::loadImage(options.topHeight, 1, 16);
        ct::Image bottomHeight = ct::loadImage(options.bottomHeight, 1, 16);
        checkSize(topHeight, width, height, "The top height map");
        checkSize(bottomHeight, width, height, "The bottom height map");
        inputs.topHeight = ct::heightMap(topHeight);
        inputs.bottomHeight = ct::heightMap(bottomHeight);
        if (settings.height <= 0.0)
            std::cerr << "Warning: height maps are only used with --height above 0" << std::endl;
    }

    std::vector<std::string> warnings;
    ct::GradientParams params = ct::resolveSettings(settings, width, height, warnings);
    const ct::LayoutInfo& layout = ct::layoutInfo(options.layout);
    if (layout.kind == ct::TileKind::Blob) {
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

    if (options.variants > 1 && !layout.variants)
        throw ct::UsageError(std::string("The ") + layout.name + " layout cannot hold several variants");
    if (!options.gameMaker.empty() && options.layout != ct::Layout::GameMaker && options.layout != ct::Layout::GameMaker16)
        throw ct::UsageError("--gamemaker needs --layout gamemaker or gamemaker16");
    if (!options.gml.empty() && options.layout != ct::Layout::Blob && options.layout != ct::Layout::GameMaker)
        throw ct::UsageError("--gml needs --layout blob or gamemaker");
    if (!options.gml.empty() && options.variants > 1)
        throw ct::UsageError("--gml uses a single variant");

    const uint64_t firstSeed = options.seed ? *options.seed : randomSeed();
    for (int sheet = 1; sheet <= options.count; ++sheet) {
        ct::TileSetOptions generation;
        generation.params = params;
        generation.seed = firstSeed + (uint64_t)(sheet - 1);
        generation.kind = layout.kind;
        generation.variants = options.variants;
        generation.colorSpace = settings.colorSpace;
        generation.weights = ct::weightOptions(settings);
        const ct::TileSet set = ct::generateTileSet(inputs, generation);

        const fs::path output = withSuffix(options.output, sheet, options.count);
        std::cout << "Seed " << generation.seed << std::endl;

        // Every layer: colour, extra maps, and the mask if asked for
        std::vector<std::pair<int, fs::path>> layers = {{0, output}};
        for (size_t m = 0; m < set.mapNames.size(); ++m)
            layers.emplace_back((int)m + 1, appendToStem(output, "_" + set.mapNames[m]));
        if (options.mask)
            layers.emplace_back(ct::MASK_LAYER, appendToStem(output, "_mask"));

        const std::vector<ct::SheetCell> cells = ct::sheetCells(set, options.layout);
        for (const auto& [layer, path] : layers) {
            ct::savePng(ct::composeSheet(set, options.layout, layer), path);
            std::cout << "Wrote " << path.string() << std::endl;
            if (!options.split)
                continue;
            const int digits = cells.size() > 100 ? 3 : 2;
            for (const ct::SheetCell& cell : cells) {
                if (cell.id == ct::NO_TILE)
                    continue;
                char suffix[16];
                std::snprintf(suffix, sizeof suffix, "_%0*d", digits, cell.index);
                ct::savePng(set.layerImage(cell.id, cell.variant, layer), appendToStem(path, suffix));
            }
            std::cout << "Wrote each tile as " << appendToStem(path, "_<n>").string() << std::endl;
        }
        writeExports(options, set, sheet, output);
        if (!options.preview.empty()) {
            fs::path preview = withSuffix(options.preview, sheet, options.count);
            ct::savePng(ct::renderPreview(set), preview);
            std::cout << "Wrote preview " << preview.string() << std::endl;
        }
    }
    return 0;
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

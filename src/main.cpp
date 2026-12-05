/**
 * @file main.cpp
 *
 * Entry point of the connected textures program
 */
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "Cli.h"
#include "Image.h"
#include "Settings.h"
#include "TileGradient.h"
#include "TileSet.h"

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


uint64_t randomSeed() {
    std::random_device device;
    return ((uint64_t)device() << 32) ^ device();
}


int run(int argc, char* argv[]) {
    ct::CliOptions options = ct::parseCommandLine(argc, argv);
    if (options.help) {
        ct::printUsage(std::cout);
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
    const ct::ImageInfo topInfo = ct::probeImage(options.top), bottomInfo = ct::probeImage(options.bottom);
    const int channels = std::max(topInfo.channels, bottomInfo.channels);
    const int depth = options.depth != 0 ? options.depth : std::max(topInfo.depth, bottomInfo.depth);
    ct::Image top = ct::loadImage(options.top, channels, depth);
    ct::Image bottom = ct::loadImage(options.bottom, channels, depth);
    if (top.width != bottom.width || top.height != bottom.height) {
        throw std::runtime_error("Top and bottom images must be the same size (" + std::to_string(top.width) + "x" +
                                 std::to_string(top.height) + " vs " + std::to_string(bottom.width) + "x" +
                                 std::to_string(bottom.height) + ")");
    }

    std::vector<std::string> warnings;
    ct::GradientParams params = ct::resolveSettings(settings, top.width, top.height, warnings);
    for (const std::string& warning : warnings)
        std::cerr << "Warning: " << warning << std::endl;

    if (!options.preview.empty()) {
        fs::path previewDir = options.preview.parent_path();
        if (!previewDir.empty() && !fs::is_directory(previewDir))
            throw std::runtime_error("Preview directory " + previewDir.string() + " does not exist");
    }

    const ct::LayoutInfo& layout = ct::layoutInfo(options.layout);
    if (options.variants > 1 && !layout.variants)
        throw ct::UsageError(std::string("The ") + layout.name + " layout cannot hold several variants");

    const uint64_t firstSeed = options.seed ? *options.seed : randomSeed();
    for (int sheet = 1; sheet <= options.count; ++sheet) {
        ct::TileSetOptions generation;
        generation.params = params;
        generation.seed = firstSeed + (uint64_t)(sheet - 1);
        generation.kind = layout.kind;
        generation.variants = options.variants;
        generation.colorSpace = settings.colorSpace;
        const ct::TileSet set = ct::generateTileSet(top, bottom, generation);

        const fs::path output = withSuffix(options.output, sheet, options.count);
        ct::savePng(ct::composeSheet(set, options.layout), output);
        std::cout << "Wrote " << output.string() << " (seed " << generation.seed << ")" << std::endl;

        if (options.split) {
            const std::vector<ct::SheetCell> cells = ct::sheetCells(set, options.layout);
            const int digits = cells.size() > 100 ? 3 : 2;
            for (const ct::SheetCell& cell : cells) {
                if (cell.id == ct::NO_TILE)
                    continue;
                char suffix[16];
                std::snprintf(suffix, sizeof suffix, "_%0*d", digits, cell.index);
                ct::savePng(set.image(cell.id, cell.variant), appendToStem(output, suffix));
            }
            std::cout << "Wrote each tile as " << appendToStem(output, "_<n>").string() << std::endl;
        }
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

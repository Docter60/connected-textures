/**
 * @file main.cpp
 *
 * Entry point of the connected textures program
 */
#include <algorithm>
#include <cstdint>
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

    // Load both textures with the larger channel count, so a grey or opaque texture is
    // converted instead of the other texture losing its colour or alpha
    int channels = std::max(ct::probeImage(options.top).channels, ct::probeImage(options.bottom).channels);
    ct::Image top = ct::loadImage(options.top, channels);
    ct::Image bottom = ct::loadImage(options.bottom, channels);
    if (top.width != bottom.width || top.height != bottom.height) {
        throw std::runtime_error("Top and bottom images must be the same size (" + std::to_string(top.width) + "x" +
                                 std::to_string(top.height) + " vs " + std::to_string(bottom.width) + "x" +
                                 std::to_string(bottom.height) + ")");
    }

    std::vector<std::string> warnings;
    ct::GradientParams params = ct::resolveSettings(settings, top.width, top.height, warnings);
    for (const std::string& warning : warnings)
        std::cerr << "Warning: " << warning << std::endl;

    uint64_t seed = options.seed ? *options.seed : randomSeed();
    ct::TileArray tiles = ct::generateTiles(top, bottom, params, seed, settings.colorSpace);
    ct::savePng(ct::composeSheet(tiles, options.layout), options.output);
    std::cout << "Wrote " << options.output.string() << " (seed " << seed << ")" << std::endl;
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

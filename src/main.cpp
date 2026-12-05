/**
 * @file main.cpp
 * 
 * Main file holding the entry main function for the connected textures program
 */
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "dr_opt.h"
#include "Image.h"
#include "TileGradient.h"
#include "TileSet.h"

namespace fs = std::filesystem;


/**
 * Settings as stored in the settings file, in pixels
 */
struct CTSettings {
    int sampleCount = 129;
    float variance = 5.0f;
    float steepness = 10.0f;
    float seamHeight = 64.0f;
};


/**
 * Prints program usage information
 */
static void printUsage(std::ostream& out) {
    out << "Usage: ct -t <top-image> -b <bottom-image> -o <output-image> [-s <settings-file>] [--seed <n>]\n"
           "\n"
           "  -t <path>   top image (the texture inside the connected area)\n"
           "  -b <path>   bottom image (the texture outside the connected area)\n"
           "  -o <path>   output PNG to write the tile sheet to\n"
           "  -s <path>   settings file (default: ./settings.txt, created if missing)\n"
           "  --seed <n>  random seed; the same seed and settings give the same tiles\n";
}


/**
 * Stores a default settings file in the settingsFilePath
 * 
 * @param settingsFilePath the path to store the settings file
 */
static void createDefaultSettingsFile(const fs::path& settingsFilePath) {
    std::ofstream outf(settingsFilePath);
    outf << "The parser only looks for lines with equal signs, so comments can exist." << std::endl;
    outf << "Spaces are allowed, but no new line whitespace." << std::endl;
    outf << std::endl;
    outf << "The amount of samples the program will use in a walking gradient" << std::endl;
    outf << "sampleCount = 129" << std::endl;
    outf << std::endl;
    outf << "Where the walking gradient will start the halfway seam" << std::endl;
    outf << "seamHeight = 64" << std::endl;
    outf << std::endl;
    outf << "The reach of the gradient's blending in pixels using euclidean distance" << std::endl;
    outf << "steepness = 10" << std::endl;
    outf << std::endl;
    outf << "The amplification applied to the walking gradient algorithm" << std::endl;
    outf << "variance = 5" << std::endl;
}

/**
 * Parses a settings file for properties and places the strings in an unordered map
 * 
 * @param settingsFilePath path to an existing settings file
 * @param settings the unordered map to store settings in
 */
static void parseSettingsFile(const fs::path& settingsFilePath, std::unordered_map<std::string, std::string>& settings) {
    std::ifstream inf(settingsFilePath);
    if (!inf) {
        throw std::runtime_error("Could not read settings file " + settingsFilePath.string());
    }
    std::string line;
    while(std::getline(inf, line)) {
        line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char ch) { return std::isspace(ch); }), line.end());
        size_t delimiterIndex = line.find('=');
        if(delimiterIndex != std::string::npos) {
            settings[line.substr(0, delimiterIndex)] = line.substr(delimiterIndex + 1);
        }
    }
}


/**
 * Parses a whole string as a number, throwing a readable error otherwise
 */
template <typename T>
static T parseNumber(const std::string& key, const std::string& value) {
    std::istringstream in(value);
    T result;
    if (!(in >> result) || !(in >> std::ws).eof()) {
        throw std::runtime_error("Setting " + key + " has an invalid value: \"" + value + "\"");
    }
    return result;
}


/**
 * Builds CTSettings from parsed key/value pairs, keeping defaults for missing keys
 */
static CTSettings loadSettings(const std::unordered_map<std::string, std::string>& settings) {
    CTSettings cts;
    auto it = settings.find("sampleCount");
    if(it != settings.end())
        cts.sampleCount = parseNumber<int>(it->first, it->second);
    it = settings.find("seamHeight");
    if(it != settings.end())
        cts.seamHeight = parseNumber<float>(it->first, it->second);
    it = settings.find("steepness");
    if(it != settings.end())
        cts.steepness = parseNumber<float>(it->first, it->second);
    it = settings.find("variance");
    if(it != settings.end())
        cts.variance = parseNumber<float>(it->first, it->second);

    if (cts.sampleCount < 3)
        throw std::runtime_error("sampleCount must be at least 3");
    if (!(cts.steepness > 0.0f))
        throw std::runtime_error("steepness must be greater than 0");
    if (!(cts.variance >= 0.0f))
        throw std::runtime_error("variance must not be negative");
    return cts;
}


static int run(int argc, char* args[]) {
    dr::setopt(argc, args);

    if (dr::hasopt("h") || dr::hasopt("-help")) {
        printUsage(std::cout);
        return 0;
    }

    // If required options weren't given, exit program
    for (const char* flag : {"t", "b", "o"}) {
        if (!dr::hasopt(flag) || dr::getopt(flag).empty()) {
            std::cerr << "Missing required option -" << flag << "\n\n";
            printUsage(std::cerr);
            return 2;
        }
    }

    fs::path topImagePath = dr::getopt("t");
    fs::path bottomImagePath = dr::getopt("b");
    fs::path outImagePath = dr::getopt("o");

    // A bare file name has an empty parent path, meaning the current directory
    fs::path outDir = outImagePath.parent_path();
    if (!outDir.empty() && !fs::is_directory(outDir)) {
        std::cerr << "Output directory " << outDir << " does not exist." << std::endl;
        return 1;
    }

    fs::path settingsPath;
    if (dr::hasopt("s")) {
        settingsPath = dr::getopt("s");
        // If optional settings file was specified but doesn't exist, exit program
        if (!fs::exists(settingsPath)) {
            std::cerr << "Could not find settings file " << settingsPath << std::endl;
            return 1;
        }
    } else {
        // If optional settings file wasn't specified, look for default settings file
        settingsPath = fs::current_path() / "settings.txt";
        // If default file doesn't exist, make one
        if (!fs::exists(settingsPath))
            createDefaultSettingsFile(settingsPath);
    }

    // Load in settings from settings file
    std::unordered_map<std::string, std::string> settings;
    parseSettingsFile(settingsPath, settings);
    CTSettings cts = loadSettings(settings);

    uint64_t seed;
    if (dr::hasopt("-seed") || dr::hasopt("seed")) {
        std::string value = dr::getopt(dr::hasopt("-seed") ? "-seed" : "seed");
        seed = parseNumber<uint64_t>("seed", value);
    } else {
        std::random_device device;
        seed = ((uint64_t)device() << 32) ^ device();
    }

    ct::Image top = ct::loadImage(topImagePath);
    ct::Image bottom = ct::loadImage(bottomImagePath);
    if (top.width != bottom.width || top.height != bottom.height)
        throw std::runtime_error("Top and bottom images do not share the same dimensions");

    // Pixel settings become fractions of the tile size
    double tileSize = std::min(top.width, top.height);
    if (cts.seamHeight <= 0.0f || cts.seamHeight >= tileSize) {
        throw std::runtime_error("seamHeight (" + std::to_string(cts.seamHeight) +
                                 ") must be between 0 and the tile size (" + std::to_string((int)tileSize) + ")");
    }
    ct::GradientParams params;
    params.width = top.width;
    params.height = top.height;
    params.seam = cts.seamHeight / tileSize;
    params.blend = cts.steepness / tileSize;
    params.samples = cts.sampleCount;
    // The original walk moved 0.5 * variance pixels per sample
    params.roughness = 0.5 * cts.variance * std::sqrt((cts.sampleCount - 1) / 6.0) / tileSize;
    for (const std::string& warning : ct::validateParams(params))
        std::cerr << "Warning: " << warning << std::endl;

    ct::TileArray tiles = ct::generateTiles(top, bottom, params, seed);
    ct::savePng(ct::composeSheet(tiles, ct::Layout::Legacy), outImagePath);
    std::cout << "Wrote " << outImagePath.string() << " (seed " << seed << ")" << std::endl;
    return 0;
}


/**
 * Main entry point of the program
 */
int main(int argc, char* args[]) {
    try {
        return run(argc, args);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
}

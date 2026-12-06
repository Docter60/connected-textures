/**
 * @file Settings.h
 *
 * Generation settings: defaults, settings files and conversion to gradient parameters
 */
#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "TileGradient.h"
#include "TileSet.h"

namespace ct {

namespace fs = std::filesystem;


/**
 * A length given either as a fraction of the tile size or, with a "px" suffix, in pixels
 */
struct Length {
    double value = 0.0;
    bool pixels = false;

    /** Converts to a fraction of a tile whose smaller side is tileSize pixels */
    double fraction(int tileSize) const { return pixels ? value / tileSize : value; }
};


/**
 * Everything that controls how tiles look. Settings files and command-line options both set
 * these by key; see applySetting for the keys.
 */
struct Settings {
    Length seam{0.5, false};
    Length blend{0.08, false};
    double roughness = 0.09;
    /** Set when roughness came from the original "variance" key, which depends on samples */
    bool roughnessIsLegacyVariance = false;
    int samples = 0;
    CurveStyle curve = CurveStyle::Walk;
    int waves = 4;
    Length scale{0.0, false};
    int octaves = 4;
    DiagonalConnect diagonals = DiagonalConnect::Top;
    ColorSpace colorSpace = ColorSpace::Linear;
    double height = 0.0;
    Dither dither = Dither::None;
    int crossings = 1;
    Length crossingSpread{0.1, false};
    int frames = 1;
    Length tide{0.0, false};
    double frameRate = 8.0;
    /** Per terrain, lowest first: texture movement over the animation, in texture sizes */
    std::vector<std::array<double, 2>> flow;
    int padding = 0; ///< pixels around every tile in sheets
    // Decorations along the seams (see Decoration)
    Length edgeWidth{0.0, false};
    Length edgeOffset{0.0, false};
    double edgeSoftness = 0.5;
    std::array<double, 4> edgeColor{0.0, 0.0, 0.0, 1.0};
    Length shadeWidth{0.0, false};
    double shade = 0.5;
    Length cliff{0.0, false};
    double cliffShade = 0.5;
    double follow = 0.0; ///< how strongly seams follow the textures' cracks (corner tiles)
    int patches = 0;     ///< patches of a neighbouring terrain in plain tile variants
    Length patchSize{0.3, false};
    /** Width of the band in which textures that do not tile are cross-faded so they do (0 = off) */
    Length tileable{0.0, false};
    /** Strength of a generated normal map sheet for 2D lighting (0 = none) */
    double normalMap = 0.0;
};


/**
 * Whether key names a setting (including the original keys kept for compatibility)
 */
bool isSettingKey(const std::string& key);


/**
 * Sets one setting from text
 *
 * @throws std::invalid_argument for an unknown key or a value that does not parse
 */
void applySetting(Settings& settings, const std::string& key, const std::string& value);


/**
 * Applies the text of a settings file on top of settings (see loadSettingsFile)
 *
 * @param source names the text in error messages
 * @throws std::runtime_error for an invalid line
 */
void applySettingsText(Settings& settings, const std::string& text, const std::string& source);


/**
 * Applies a settings file on top of settings. Lines look like "key = value"; text after '#'
 * and lines without '=' are ignored, so files written for the original program still load.
 *
 * @throws std::runtime_error if the file cannot be read or has an invalid line
 */
void loadSettingsFile(Settings& settings, const fs::path& path);


/**
 * Writes settings to a file, with comments describing each key
 *
 * @throws std::runtime_error if the file cannot be written
 */
void writeSettingsFile(const Settings& settings, const fs::path& path);


/** The height blending and dithering settings */
WeightOptions weightOptions(const Settings& settings);


/**
 * Copies the settings that are not gradient parameters (crossings, animation, colour space,
 * weights) into tile set options, converting lengths for a tile size
 */
void applyTileSetSettings(const Settings& settings, int width, int height, TileSetOptions& options);


/**
 * Converts settings to gradient parameters for a tile size and validates them
 *
 * @param warnings receives a message for each value that had to be adjusted
 * @throws std::invalid_argument if the settings cannot produce a valid tile set
 */
GradientParams resolveSettings(const Settings& settings, int width, int height, std::vector<std::string>& warnings);

} // namespace ct

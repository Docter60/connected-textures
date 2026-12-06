/**
 * @file Settings.cpp
 *
 * Settings implementation file
 */
#include "Settings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace ct {

namespace {

std::string trim(const std::string& text) {
    size_t begin = 0, end = text.size();
    while (begin < end && std::isspace((unsigned char)text[begin]))
        ++begin;
    while (end > begin && std::isspace((unsigned char)text[end - 1]))
        --end;
    return text.substr(begin, end - begin);
}


std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}


template <typename T>
T parseNumber(const std::string& key, const std::string& text) {
    std::istringstream in(text);
    T value;
    if (!(in >> value) || !(in >> std::ws).eof())
        throw std::invalid_argument(key + ": \"" + text + "\" is not a valid number");
    return value;
}


/** Parses "#rrggbb" or "#rrggbbaa" into samples from 0 to 1 */
std::array<double, 4> parseColor(const std::string& key, const std::string& text) {
    std::string t = lower(trim(text));
    if (!t.empty() && t[0] == '#')
        t.erase(0, 1);
    if ((t.size() != 6 && t.size() != 8) || t.find_first_not_of("0123456789abcdef") != std::string::npos)
        throw std::invalid_argument(key + " needs a colour like #203040 or #20304080, not \"" + text + "\"");
    std::array<double, 4> color{0.0, 0.0, 0.0, 1.0};
    for (size_t i = 0; i < t.size() / 2; ++i)
        color[i] = std::stoi(t.substr(2 * i, 2), nullptr, 16) / 255.0;
    return color;
}


std::string formatColor(const std::array<double, 4>& color) {
    char text[10];
    std::snprintf(text, sizeof text, "#%02x%02x%02x%02x", (int)std::lround(color[0] * 255), (int)std::lround(color[1] * 255),
                  (int)std::lround(color[2] * 255), (int)std::lround(color[3] * 255));
    return text;
}


/** Parses "0.25" as a fraction or "32px" as pixels; bare numbers are pixels if pixelsByDefault */
Length parseLength(const std::string& key, const std::string& text, bool pixelsByDefault) {
    std::string t = lower(trim(text));
    bool pixels = pixelsByDefault;
    if (t.size() > 2 && t.compare(t.size() - 2, 2, "px") == 0) {
        pixels = true;
        t = trim(t.substr(0, t.size() - 2));
    }
    return {parseNumber<double>(key, t), pixels};
}


std::string formatNumber(double value) {
    std::ostringstream out;
    out << value;
    return out.str();
}


std::string formatLength(const Length& length) {
    return formatNumber(length.value) + (length.pixels ? "px" : "");
}


const char* ditherName(Dither dither) {
    switch (dither) {
    case Dither::Ordered: return "ordered";
    case Dither::Noise: return "noise";
    default: return "none";
    }
}


const char* curveName(CurveStyle style) {
    switch (style) {
    case CurveStyle::Wave: return "wave";
    case CurveStyle::Fractal: return "fractal";
    default: return "walk";
    }
}

} // namespace


bool isSettingKey(const std::string& key) {
    static const char* keys[] = {"seam", "blend", "roughness", "samples", "curve", "waves", "scale", "octaves",
                                 "diagonals", "colorspace", "height", "dither", "crossings", "crossing-spread",
                                 "frames", "tide", "framerate", "flow", "padding", "edge-width", "edge-offset",
                                 "edge-softness", "edge-color", "shade-width", "shade", "cliff", "cliff-shade", "follow", "patches",
                                 "patch-size", "tileable", "normal-map",
                                 "seamHeight", "steepness", "variance", "sampleCount"};
    return std::find(std::begin(keys), std::end(keys), key) != std::end(keys);
}


void applySetting(Settings& settings, const std::string& key, const std::string& rawValue) {
    const std::string value = trim(rawValue);
    if (key == "seam") {
        settings.seam = parseLength(key, value, false);
    } else if (key == "seamHeight") {
        settings.seam = parseLength(key, value, true);
    } else if (key == "blend") {
        settings.blend = parseLength(key, value, false);
    } else if (key == "steepness") {
        settings.blend = parseLength(key, value, true);
    } else if (key == "roughness") {
        settings.roughness = parseNumber<double>(key, value);
        settings.roughnessIsLegacyVariance = false;
    } else if (key == "variance") {
        settings.roughness = parseNumber<double>(key, value);
        settings.roughnessIsLegacyVariance = true;
    } else if (key == "samples" || key == "sampleCount") {
        settings.samples = parseNumber<int>(key, value);
    } else if (key == "curve") {
        std::string v = lower(value);
        if (v == "walk")
            settings.curve = CurveStyle::Walk;
        else if (v == "wave")
            settings.curve = CurveStyle::Wave;
        else if (v == "fractal")
            settings.curve = CurveStyle::Fractal;
        else
            throw std::invalid_argument("curve must be \"walk\", \"wave\" or \"fractal\", not \"" + value + "\"");
    } else if (key == "waves") {
        settings.waves = parseNumber<int>(key, value);
    } else if (key == "scale") {
        settings.scale = parseLength(key, value, false);
    } else if (key == "octaves") {
        settings.octaves = parseNumber<int>(key, value);
    } else if (key == "diagonals") {
        std::string v = lower(value);
        if (v == "top")
            settings.diagonals = DiagonalConnect::Top;
        else if (v == "bottom")
            settings.diagonals = DiagonalConnect::Bottom;
        else
            throw std::invalid_argument("diagonals must be \"top\" or \"bottom\", not \"" + value + "\"");
    } else if (key == "colorspace") {
        std::string v = lower(value);
        if (v == "linear")
            settings.colorSpace = ColorSpace::Linear;
        else if (v == "srgb")
            settings.colorSpace = ColorSpace::Srgb;
        else
            throw std::invalid_argument("colorspace must be \"linear\" or \"srgb\", not \"" + value + "\"");
    } else if (key == "height") {
        double height = parseNumber<double>(key, value);
        if (!(height >= 0.0))
            throw std::invalid_argument("height must not be negative");
        settings.height = height;
    } else if (key == "dither") {
        std::string v = lower(value);
        if (v == "none")
            settings.dither = Dither::None;
        else if (v == "ordered")
            settings.dither = Dither::Ordered;
        else if (v == "noise")
            settings.dither = Dither::Noise;
        else
            throw std::invalid_argument("dither must be \"none\", \"ordered\" or \"noise\", not \"" + value + "\"");
    } else if (key == "crossings") {
        int crossings = parseNumber<int>(key, value);
        if (crossings < 1 || crossings > 4)
            throw std::invalid_argument("crossings must be between 1 and 4");
        settings.crossings = crossings;
    } else if (key == "crossing-spread") {
        settings.crossingSpread = parseLength(key, value, false);
    } else if (key == "frames") {
        int frames = parseNumber<int>(key, value);
        if (frames < 1 || frames > 64)
            throw std::invalid_argument("frames must be between 1 and 64");
        settings.frames = frames;
    } else if (key == "tide") {
        settings.tide = parseLength(key, value, false);
    } else if (key == "framerate") {
        double rate = parseNumber<double>(key, value);
        if (!(rate > 0.0))
            throw std::invalid_argument("framerate must be above 0");
        settings.frameRate = rate;
    } else if (key == "tileable") {
        Length length = parseLength(key, value, false);
        if (!(length.value >= 0.0) || (!length.pixels && length.value > 0.5))
            throw std::invalid_argument("tileable must be between 0 and 0.5 (or a number of pixels)");
        settings.tileable = length;
    } else if (key == "normal-map") {
        double strength = parseNumber<double>(key, value);
        if (!(strength >= 0.0 && strength <= 20.0))
            throw std::invalid_argument("normal-map must be between 0 and 20");
        settings.normalMap = strength;
    } else if (key == "padding") {
        int padding = parseNumber<int>(key, value);
        if (padding < 0 || padding > 64)
            throw std::invalid_argument("padding must be between 0 and 64 pixels");
        settings.padding = padding;
    } else if (key == "edge-width" || key == "shade-width" || key == "cliff") {
        Length length = parseLength(key, value, false);
        if (!(length.value >= 0.0))
            throw std::invalid_argument(key + " must not be negative");
        (key == "edge-width" ? settings.edgeWidth : key == "shade-width" ? settings.shadeWidth : settings.cliff) = length;
    } else if (key == "patches") {
        int patches = parseNumber<int>(key, value);
        if (patches < 0 || patches > 8)
            throw std::invalid_argument("patches must be between 0 and 8");
        settings.patches = patches;
    } else if (key == "patch-size") {
        settings.patchSize = parseLength(key, value, false);
        if (!(settings.patchSize.value > 0.0))
            throw std::invalid_argument("patch-size must be above 0");
    } else if (key == "edge-offset") {
        settings.edgeOffset = parseLength(key, value, false);
    } else if (key == "edge-softness" || key == "shade" || key == "cliff-shade" || key == "follow") {
        double amount = parseNumber<double>(key, value);
        if (!(amount >= 0.0 && amount <= 1.0))
            throw std::invalid_argument(key + " must be between 0 and 1");
        (key == "edge-softness" ? settings.edgeSoftness
         : key == "shade"       ? settings.shade
         : key == "follow"      ? settings.follow
                                : settings.cliffShade) = amount;
    } else if (key == "edge-color") {
        settings.edgeColor = parseColor(key, value);
    } else if (key == "flow") {
        // Pairs "dx,dy" separated by spaces, one per terrain, lowest first
        std::vector<std::array<double, 2>> flow;
        std::istringstream in(value);
        std::string pair;
        while (in >> pair) {
            size_t comma = pair.find(',');
            if (comma == std::string::npos)
                throw std::invalid_argument("flow needs \"dx,dy\" pairs, one per terrain, not \"" + value + "\"");
            flow.push_back({parseNumber<double>(key, pair.substr(0, comma)), parseNumber<double>(key, pair.substr(comma + 1))});
        }
        settings.flow = flow;
    } else {
        throw std::invalid_argument("Unknown setting \"" + key + "\"");
    }
}


void applySettingsText(Settings& settings, const std::string& text, const std::string& source) {
    std::istringstream in(text);
    std::string line;
    int lineNumber = 0;
    while (std::getline(in, line)) {
        ++lineNumber;
        // "#" starts a comment, except at the start of a value ("edge-color = #203040")
        size_t comment = line.find('#');
        if (comment != std::string::npos && trim(line.substr(0, comment)).size() > 0 &&
            trim(line.substr(0, comment)).back() == '=')
            comment = line.find('#', comment + 1);
        if (comment != std::string::npos)
            line.erase(comment);
        size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;
        try {
            applySetting(settings, trim(line.substr(0, equals)), line.substr(equals + 1));
        } catch (const std::invalid_argument& e) {
            throw std::runtime_error(source + ":" + std::to_string(lineNumber) + ": " + e.what());
        }
    }
}


void loadSettingsFile(Settings& settings, const fs::path& path) {
    std::ifstream in(path);
    if (!in)
        throw std::runtime_error("Could not read settings file " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    applySettingsText(settings, text.str(), path.string());
}


void writeSettingsFile(const Settings& settings, const fs::path& path) {
    std::ofstream out(path);
    if (!out)
        throw std::runtime_error("Could not write settings file " + path.string());
    out << "# Connected textures settings. Lines are \"key = value\"; text after # is ignored.\n"
           "# Lengths are fractions of the tile size (0.5 = half a tile); add \"px\" for pixels.\n"
           "\n"
           "# Where seams cross tile edges, measured from the top-texture corner\n"
           "seam = " << formatLength(settings.seam) << "\n"
           "\n"
           "# Distance from the seam at which blending reaches the pure texture (0 = hard edge)\n"
           "blend = " << formatLength(settings.blend) << "\n"
           "\n";
    if (settings.roughnessIsLegacyVariance) {
        out << "# Seam wobble, as the original program's per-sample step (in pixels, times 2)\n"
               "variance = " << formatNumber(settings.roughness) << "\n";
    } else {
        out << "# Typical distance the seam wanders from a smooth line, as a fraction of the tile\n"
               "roughness = " << formatNumber(settings.roughness) << "\n";
    }
    out << "\n"
           "# Seam shape: walk (jagged random walk), wave (smooth summed sine waves) or fractal\n"
           "# (layered smooth noise)\n"
           "curve = " << curveName(settings.curve) << "\n"
           "\n"
           "# Number of sine waves for curve = wave\n"
           "waves = " << settings.waves << "\n"
           "\n"
           "# Size of the wiggles: walk = distance between random steps (0 = every pixel),\n"
           "# fractal = largest wavelength (0 = a quarter tile)\n"
           "scale = " << formatLength(settings.scale) << "\n"
           "\n"
           "# Number of noise layers for curve = fractal\n"
           "octaves = " << settings.octaves << "\n"
           "\n"
           "# Seam samples across one tile; 0 uses one per pixel\n"
           "samples = " << settings.samples << "\n"
           "\n"
           "# Which texture stays connected through the two diagonal tiles: top or bottom\n"
           "diagonals = " << (settings.diagonals == DiagonalConnect::Top ? "top" : "bottom") << "\n"
           "\n"
           "# Colour space for mixing: linear (keeps brightness through transitions) or srgb\n"
           "colorspace = " << (settings.colorSpace == ColorSpace::Linear ? "linear" : "srgb") << "\n"
           "\n"
           "# Height-based blending strength (0 = off): in transitions the higher texture wins\n"
           "height = " << formatNumber(settings.height) << "\n"
           "\n"
           "# Pixel-art transitions: none (smooth), ordered (Bayer pattern) or noise\n"
           "dither = " << ditherName(settings.dither) << "\n"
           "\n"
           "# Points at which seams may cross each tile edge (1-4); more vary coastlines (dual layout)\n"
           "crossings = " << settings.crossings << "\n"
           "\n"
           "# Distance of the outermost crossing points from the seam\n"
           "crossing-spread = " << formatLength(settings.crossingSpread) << "\n"
           "\n"
           "# Animation frames (1 = still); seams move through a loop\n"
           "frames = " << settings.frames << "\n"
           "\n"
           "# How far the seams move to and fro over the animation, like a tide\n"
           "tide = " << formatLength(settings.tide) << "\n"
           "\n"
           "# Animation frames per second, for engine files\n"
           "framerate = " << formatNumber(settings.frameRate) << "\n"
           "\n"
           "# Pixels around every tile in sheets, repeating its edges (stops texture bleeding)\n"
           "padding = " << settings.padding << "\n"
           "\n"
           "# Texture movement over the animation, per terrain (lowest first) as dx,dy in texture\n"
           "# sizes, for example \"0,1 0,0\" for a bottom texture flowing down\n"
           "flow =";
    for (const auto& f : settings.flow)
        out << " " << formatNumber(f[0]) << "," << formatNumber(f[1]);
    out << "\n"
           "\n"
           "# A band along the seams (0 = none): its width, where its middle lies (from the seam,\n"
           "# positive towards the lower terrain), how softly it fades (0-1) and its colour\n"
           "edge-width = " << formatLength(settings.edgeWidth) << "\n"
           "edge-offset = " << formatLength(settings.edgeOffset) << "\n"
           "edge-softness = " << formatNumber(settings.edgeSoftness) << "\n"
           "edge-color = " << formatColor(settings.edgeColor) << "\n"
           "\n"
           "# A shade on the lower terrain beside the seams: its width (0 = none) and darkness (0-1)\n"
           "shade-width = " << formatLength(settings.shadeWidth) << "\n"
           "shade = " << formatNumber(settings.shade) << "\n"
           "\n"
           "# Cliff walls below raised terrain: their height (0 = none) and how dark their foot is (0-1)\n"
           "cliff = " << formatLength(settings.cliff) << "\n"
           "cliff-shade = " << formatNumber(settings.cliffShade) << "\n"
           "\n"
           "# How strongly seams follow the low parts (cracks, gaps) of the textures, 0-1 (corner tiles)\n"
           "follow = " << formatNumber(settings.follow) << "\n"
           "\n"
           "# Patches of a neighbouring terrain in every variant but the first of the plain tiles,\n"
           "# and their largest size\n"
           "patches = " << settings.patches << "\n"
           "patch-size = " << formatLength(settings.patchSize) << "\n"
           "\n"
           "# Textures that do not tile: the width of the band at their edges in which each is\n"
           "# cross-faded with itself moved by half its size, so it tiles (0 = they tile already)\n"
           "tileable = " << formatLength(settings.tileable) << "\n"
           "\n"
           "# A normal map sheet for 2D lighting, from the terrains' heights and the textures'\n"
           "# brightness: its strength (0 = none; 1 is gentle)\n"
           "normal-map = " << formatNumber(settings.normalMap) << "\n";
    if (!out)
        throw std::runtime_error("Could not write settings file " + path.string());
}


WeightOptions weightOptions(const Settings& settings) {
    WeightOptions options;
    options.height = settings.height;
    options.dither = settings.dither;
    return options;
}


void applyTileSetSettings(const Settings& settings, int width, int height, TileSetOptions& options) {
    const int tileSize = std::min(width, height);
    options.crossings = settings.crossings;
    options.crossingSpread = settings.crossingSpread.fraction(tileSize);
    options.frames = settings.frames;
    if (settings.normalMap > 0.0)
        options.normalStrength = settings.normalMap;
    options.tide = settings.tide.fraction(tileSize);
    options.flow = settings.flow;
    options.colorSpace = settings.colorSpace;
    options.weights = weightOptions(settings);
    Decoration& d = options.decoration;
    d.edgeWidth = settings.edgeWidth.fraction(tileSize);
    d.edgeOffset = settings.edgeOffset.fraction(tileSize);
    d.edgeSoftness = settings.edgeSoftness;
    d.edgeColor = settings.edgeColor;
    d.shadeWidth = settings.shadeWidth.fraction(tileSize);
    d.shade = settings.shade;
    d.cliff = settings.cliff.fraction(tileSize);
    d.cliffShade = settings.cliffShade;
    options.follow = settings.follow;
    options.patches = settings.patches;
    options.patchSize = settings.patchSize.fraction(tileSize);
}


GradientParams resolveSettings(const Settings& settings, int width, int height, std::vector<std::string>& warnings) {
    const int tileSize = std::min(width, height);
    if (settings.seam.pixels && !(settings.seam.value > 0.0 && settings.seam.value < tileSize)) {
        throw std::invalid_argument("seam (" + formatLength(settings.seam) + ") must be between 0 and the tile size (" +
                                    std::to_string(tileSize) + "px)");
    }

    GradientParams params;
    params.width = width;
    params.height = height;
    params.seam = settings.seam.fraction(tileSize);
    params.blend = settings.blend.fraction(tileSize);
    params.samples = settings.samples;
    params.style = settings.curve;
    params.waves = settings.waves;
    params.scale = settings.scale.fraction(tileSize);
    params.octaves = settings.octaves;
    params.diagonals = settings.diagonals;
    if (settings.roughnessIsLegacyVariance) {
        // The original walk moved 0.5 * variance pixels per sample
        int samples = settings.samples > 0 ? settings.samples : std::max(width, height) + 1;
        params.roughness = 0.5 * settings.roughness * std::sqrt(std::max(samples - 1, 1) / 6.0) / tileSize;
    } else {
        params.roughness = settings.roughness;
    }

    params.spread = (settings.crossings > 1 ? settings.crossingSpread.fraction(tileSize) : 0.0) +
                    (settings.frames > 1 ? settings.tide.fraction(tileSize) : 0.0);

    // Room for decorations, as generateTileSet makes it
    TileSetOptions decorated;
    applyTileSetSettings(settings, width, height, decorated);
    if (decorated.decoration.any()) {
        params.signedDistance = true;
        params.reach = decorated.decoration.reach();
        params.cliff = decorated.decoration.cliff;
    }

    std::vector<std::string> adjusted = validateParams(params);
    warnings.insert(warnings.end(), adjusted.begin(), adjusted.end());
    return params;
}

} // namespace ct

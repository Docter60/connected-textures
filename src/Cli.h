/**
 * @file Cli.h
 *
 * Command-line parsing
 */
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "TileSet.h"

namespace ct {

namespace fs = std::filesystem;


/**
 * Thrown for invalid command lines; main reports it with usage text and exit code 2
 */
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};


/** Extra texture maps given with --map: top and bottom, or one per --terrain (lowest first) */
struct MapOption {
    std::string name;
    std::optional<MapKind> kind; ///< unset: normal if the name contains "normal", data otherwise
    std::vector<fs::path> paths;
};


struct CliOptions {
    fs::path top;
    fs::path bottom;
    /** Textures given with --terrain, lowest first; "none" is a transparent terrain */
    std::vector<fs::path> terrains;
    fs::path output;
    fs::path settingsFile;
    fs::path writeSettings;
    std::optional<uint64_t> seed;
    Layout layout = Layout::Dual;
    bool hex = false;   ///< --layout hex: hexagonal tiles (see Hex.h)
    fs::path preview;
    int count = 1;
    /** Versions of every tile generated into one sheet */
    int variants = 1;
    /** Output bits per sample: 8, 16, or 0 to use the larger of the inputs' */
    int depth = 0;
    bool split = false;
    bool mask = false;
    std::vector<MapOption> maps;
    fs::path tiled;     ///< Tiled tile set to write
    fs::path godot;     ///< Godot TileSet resource to write
    fs::path gameMaker; ///< GameMaker auto tile instructions to write
    fs::path gml;       ///< GameMaker Studio 2.3+ script to write
    fs::path gml1;      ///< GameMaker 1 script to write
    fs::path gdscript;  ///< Godot dual-grid script to write
    fs::path godotShader; ///< Godot runtime shader to write
    fs::path gmShader;    ///< GameMaker runtime shader to write (.vsh, .fsh and setup GML)
    fs::path glsl;        ///< GLSL runtime shader to write
    fs::path json;      ///< sheet description to write
    fs::path check;     ///< --check: a sheet description whose sheet to check, instead of generating
    bool unity = false; ///< write Unity rule tiles and import settings next to the sheet
    fs::path ldtk;      ///< LDtk project to write
    fs::path level;     ///< --level: a painted map of terrains (see Level.h)
    std::vector<fs::path> levelOut; ///< --level-out: the level for engines, by extension
    fs::path gameMakerPackage; ///< GameMaker local package (.yymps) to write
    fs::path godotProject;     ///< folder to write a Godot project into
    fs::path edgeTexture;  ///< texture for the band along the seams
    fs::path cliffTexture; ///< texture for cliff walls
    std::map<int, uint64_t> tileSeeds; ///< --tile-seed: seeds of single tiles by id
    fs::path palette;   ///< palette to snap the colours to
    int colors = 0;     ///< colours of a palette made from the sheet; 0 = none
    bool isometric = false; ///< project the tiles to isometric diamonds
    bool watch = false;     ///< generate again whenever an input file changes
    fs::path batch;         ///< manifest of command lines to run, one per line
    fs::path atlas;         ///< with batch: pack all sheets into this image
    int isoWidth = 0;       ///< width of the diamonds; 0 = from the tile size
    fs::path topHeight;
    fs::path bottomHeight;
    std::vector<fs::path> heights; ///< height maps given with --heights, one per terrain
    bool help = false;
    bool version = false;
    /** Settings given as options, in command-line order, applied after the settings file */
    std::vector<std::pair<std::string, std::string>> settings;
};


/**
 * Parses the command line. Options take their value as the next argument or after '='
 * (--seam=0.4). Any settings key can be given as a long option (--seam 0.4).
 *
 * @throws UsageError if the command line is invalid
 */
CliOptions parseCommandLine(int argc, const char* const argv[]);


/**
 * Prints usage text
 */
void printUsage(std::ostream& out);

} // namespace ct

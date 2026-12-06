/**
 * @file Cli.cpp
 *
 * Cli implementation file
 */
#include "Cli.h"

#include <optional>
#include <sstream>

#include "Settings.h"

namespace ct {

void printUsage(std::ostream& out) {
    out << "Usage: ct -t <top-image> -b <bottom-image> -o <output.png> [options]\n"
           "       ct --terrain <image> --terrain <image> ... -o <output.png> [options]\n"
           "\n"
           "Generates connected tiles that blend a top texture into a bottom texture.\n"
           "\n"
           "Required:\n"
           "  -t, --top <path>         top texture (inside the connected area)\n"
           "  -b, --bottom <path>      bottom texture (outside it); same size as the top;\n"
           "                           \"none\" for transparency, to stack tiles in layers\n"
           "      --terrain <path>     instead of -t and -b: two to eight terrains, lowest first,\n"
           "                           each given with its own --terrain (\"none\" allowed)\n"
           "  -o, --output <path>      PNG file to write the tile sheet to\n"
           "\n"
           "Options:\n"
           "  -s, --settings <path>    settings file (default: ./settings.txt if it exists)\n"
           "      --seed <n>           random seed; the same seed and settings give the same tiles\n"
           "      --tile-seed <id>=<n>,...\n"
           "                           seeds for single corner tiles (ids as in --json): reroll a\n"
           "                           tile, or keep it while --seed changes\n"
           "      --layout <name>      sheet arrangement:\n"
           "                           dual: all 16 corner tiles in a 4x4 grid (default)\n"
           "                           legacy: the original 5x3 sheet (no diagonal tiles)\n"
           "                           blob: the 47 blob tiles (one per map cell), 8 per row,\n"
           "                             then the plain bottom texture\n"
           "                           gamemaker: GameMaker tile set for the 47-tile auto tile\n"
           "                           gamemaker16: GameMaker tile set for the 16-tile auto tile\n"
           "                           rpgmaker: RPG Maker MV/MZ/VX/VX Ace autotile (A2 block)\n"
           "                           rpgmaker-xp: RPG Maker XP autotile\n"
           "                           paths: 16 path tiles that join their side neighbours\n"
           "                             (roads, rivers), after the plain bottom texture\n"
           "                           hex: 64 pointy-top hexagon tiles a terrain (one per map\n"
           "                             cell, odd rows half a tile right) after the plain\n"
           "                             lowest texture; with --preview, --godot, --json\n"
           "      --isometric          make 2:1 diamond tiles for isometric maps from the (square)\n"
           "                           tiles, as the ground looks in an isometric view\n"
           "      --iso-width <px>     width of the diamonds, a multiple of 4 (default: the tile\n"
           "                           size rounded down to one); implies --isometric\n"
           "      --variants <n>       generate n versions of every tile into the same sheet,\n"
           "                           side by side; a map can mix them to hide repetition\n"
           "      --count <n>          generate n sheets with consecutive seeds, written as\n"
           "                           <output>_1.png, <output>_2.png, ...\n"
           "      --depth <8|16>       bits per sample of the output (default: as the inputs)\n"
           "      --palette <path>     snap the colours to a palette and write indexed PNGs: a\n"
           "                           .gpl, .hex or paint.net .txt file, or an image of its colours\n"
           "      --colors <n>         likewise, with a palette of n colours made from the sheet\n"
           "      --split             also write each tile to its own file, <output>_<mask>.png\n"
           "      --preview <path>     also render a sample map built from the tiles\n"           "      --mask               also write the blend weights as <output>_mask.png\n"
           "                           (16-bit grey: white = top texture)\n"
           "      --map <name>[:<kind>]=<top>,<bottom>\n"
           "                           blend another pair of maps (normal, height, roughness...)\n"
           "                           the same way, into <output>_<name>.png; kind is color,\n"
           "                           data or normal (default: normal if the name contains\n"
           "                           \"normal\", otherwise data); may be repeated; with\n"
           "                           --terrain, give a map per terrain, lowest first\n"
           "      --top-height <path>, --bottom-height <path>\n"
           "                           height maps for height blending (default: brightness)\n"
           "      --heights <path>,<path>,...\n"
           "                           with --terrain: a height map per terrain, lowest first\n"
           "\n"
           "Files for engines and editors (written next to the sheet, referring to it):\n"
           "      --tiled <path.tsx>   Tiled tile set with terrains for automatic painting\n"
           "      --godot <path.tres>  Godot 4 TileSet with a terrain set\n"
           "      --gamemaker <path.txt>\n"
           "                           GameMaker auto tile setup (gamemaker and gamemaker16 layouts)\n"
           "      --gdscript <path.gd> Godot 4 script for a TileMapLayer that draws corner tiles\n"
           "                           as a dual grid over a layer you paint terrains on\n"
           "      --gml <path.gml>     GameMaker Studio 2.3+ functions that fill a tile map from a\n"
           "                           ds_grid of terrains, for code-generated maps\n"
           "      --gml1 <path.gml>    GameMaker 1 script that places tiles from a ds_grid\n"
           "      --json <path.json>   description of every tile in the sheet, for your own code\n"
           "      --unity              Unity rule tiles (2D Tilemap Extras): <output>.png.meta, which\n"
           "                           slices the sheet, and <output>_<terrain>.asset per terrain\n"
           "      --ldtk <path.ldtk>   LDtk project with an IntGrid layer whose auto rules paint the\n"
           "                           tiles (and with --level, a level painted with it)\n"
           "      --gamemaker-package <path.yymps>\n"
           "                           GameMaker local package (Tools > Import Local Package): sheet,\n"
           "                           tile set, scripts, and an object that draws the level\n"
           "      --godot-project <folder>\n"
           "                           a Godot 4 project that shows the tile set in a level\n"
           "      --level <map.txt>    a level to draw: a row of terrain digits per line, one per\n"
           "                           map point (corner layouts) or cell (blob, paths); the\n"
           "                           packages use it, or the preview's map without it\n"
           "      --level-out <path>   write the level for an engine, by extension: .tmx (Tiled\n"
           "                           map; needs --tiled), .tscn (Godot scene; needs --godot),\n"
           "                           .gml (GameMaker function; _gm1.gml for GameMaker 1), .png\n"
           "                           (picture) or .txt; may be repeated\n"
           "Runtime shaders, which mix the textures in the game by the mask sheet (written too):\n"
           "      --godot-shader <path.gdshader>\n"
           "                           Godot 4 shader for a TileMapLayer (with --godot, also writes\n"
           "                           a TileSet for the mask sheet, <path>_mask.tres)\n"
           "      --gm-shader <path>   GameMaker shader: <path>.vsh, <path>.fsh and <path>_setup.gml\n"
           "      --glsl <path.frag>   GLSL 3.30 fragment shader for your own engine\n"
           "\n"
           "      --check <sheet.json> check a sheet against its description (--json): that every\n"
           "                           pair of tiles that can lie side by side joins without a\n"
           "                           step, for example after painting over tiles; generates\n"
           "                           nothing\n"
           "      --watch              keep running, and generate again whenever an input changes\n"
           "      --batch <manifest>   run every command line in the manifest (one per line,\n"
           "                           without \"ct\"; paths relative to the manifest; # comments)\n"
           "      --atlas <path.png>   with --batch: also pack every sheet into one image, with a\n"
           "                           JSON index of where each went (<path>.json)\n"
           "      --write-settings <path>\n"
           "                           save the effective settings to a file\n"
           "  -h, --help               show this help\n"
           "      --version            show the version\n"
           "\n"
           "Settings (also allowed in the settings file; lengths are fractions of the tile,\n"
           "or pixels with a px suffix):\n"
           "      --seam <length>      where seams cross tile edges (default 0.5)\n"
           "      --blend <length>     how far blending reaches from the seam; 0 = hard edge\n"
           "                           (default 0.08)\n"
           "      --roughness <n>      how far the seam wanders (default 0.09)\n"
           "      --curve <walk|wave|fractal>\n"
           "                           jagged random walk, smooth waves or layered noise\n"
           "                           (default walk)\n"
           "      --waves <n>          number of waves for --curve wave (default 4)\n"
           "      --scale <length>     size of the wiggles for walk and fractal (default 0: auto)\n"
           "      --octaves <n>        noise layers for --curve fractal (default 4)\n"
           "      --samples <n>        seam samples across a tile; 0 = one per pixel (default 0)\n"
           "      --diagonals <top|bottom>\n"
           "                           texture that stays connected in diagonal tiles (default top)\n"
           "      --colorspace <linear|srgb>\n"
           "                           colour space for mixing the textures (default linear)\n"
           "      --height <n>         height blending strength, 0 = off (default 0; try 0.5)\n"
           "      --dither <none|ordered|noise>\n"
           "                           pixel-art transitions without mixed colours (default none);\n"
           "                           with --blend 0, edges are hard\n"
           "      --crossings <n>      points at which seams may cross each edge, 1-4 (default 1);\n"
           "                           more give varied coastlines (dual layout and own code)\n"
           "      --crossing-spread <length>\n"
           "                           distance of the outermost crossings from --seam (default 0.1)\n"
           "      --frames <n>         animation frames, side by side (default 1)\n"
           "      --tide <length>      how far seams move to and fro over the animation (default 0)\n"
           "      --flow \"<dx>,<dy> ...\"\n"
           "                           texture movement over the animation per terrain, lowest\n"
           "                           first, in texture sizes (whole numbers loop seamlessly)\n"
           "      --framerate <n>      animation frames per second in engine files (default 8)\n"
           "      --follow <n>         how strongly seams follow the textures' cracks and gaps\n"
           "                           (their height maps), 0-1 (default 0; corner layouts)\n"
           "      --patches <n>        patches of a neighbouring terrain in the plain tiles of every\n"
           "                           variant but the first, 0-8 (default 0; needs --variants)\n"
           "      --patch-size <length>\n"
           "                           largest patch diameter (default 0.3)\n"
           "      --padding <px>       pixels around every tile in the sheet, repeating its edges,\n"
           "                           against texture bleeding (default 0)\n"
           "      --tileable <length>  cross-fade textures that do not tile with themselves moved by\n"
           "                           half, in a band this wide at their edges (default 0 = off)\n"
           "      --normal-map <n>     also write a normal map sheet <output>_normal.png for 2D\n"
           "                           lighting, this strong (default 0 = none; 1 is gentle); the\n"
           "                           Godot tile set then lights with it\n"
           "\n"
           "Decorations along the seams (colour only; lengths as above):\n"
           "      --edge-width <length>\n"
           "                           width of a band along the seams, 0 = none (default 0)\n"
           "      --edge-offset <length>\n"
           "                           band middle from the seam, + towards the lower terrain\n"
           "      --edge-softness <n>  how softly the band fades, 0-1 (default 0.5)\n"
           "      --edge-color <#rrggbb[aa]>\n"
           "                           band colour (default #000000)\n"
           "      --edge-texture <path>\n"
           "                           texture for the band instead of the colour\n"
           "      --shade-width <length>\n"
           "                           width of a shade on the lower terrain beside the seams\n"
           "      --shade <n>          darkness of the shade at the seam, 0-1 (default 0.5)\n"
           "      --cliff <length>     height of cliff walls below raised terrain, 0 = none\n"
           "      --cliff-shade <n>    how dark the foot of the walls is, 0-1 (default 0.5)\n"
           "      --cliff-texture <path>\n"
           "                           wall texture (default: the raised terrain, darkened)\n";
}


namespace {

/** Splits "a,b,c" into paths; empty parts are refused */
std::vector<fs::path> splitPaths(const std::string& text) {
    std::vector<fs::path> paths;
    size_t start = 0;
    while (true) {
        size_t comma = text.find(',', start);
        std::string part = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        if (part.empty())
            throw UsageError("Empty path in \"" + text + "\"");
        paths.push_back(part);
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    return paths;
}


/** Parses "name[:kind]=top,bottom" or "name[:kind]=lowest,...,highest" */
MapOption parseMapOption(const std::string& text) {
    const std::string usage = "--map needs name=top,bottom or name:kind=top,bottom, not \"" + text + "\"";
    size_t equals = text.find('=');
    if (equals == std::string::npos)
        throw UsageError(usage);
    MapOption map;
    map.name = text.substr(0, equals);
    size_t colon = map.name.find(':');
    if (colon != std::string::npos) {
        std::string kind = map.name.substr(colon + 1);
        map.name.erase(colon);
        if (kind == "color")
            map.kind = MapKind::Color;
        else if (kind == "data")
            map.kind = MapKind::Data;
        else if (kind == "normal")
            map.kind = MapKind::Normal;
        else
            throw UsageError("--map kind must be color, data or normal, not \"" + kind + "\"");
    }
    if (map.name.empty() || map.name == "mask" ||
        map.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        throw UsageError("--map name must be letters, digits, '_' or '-' (and not \"mask\"), not \"" + map.name + "\"");
    map.paths = splitPaths(text.substr(equals + 1));
    if (map.paths.size() < 2)
        throw UsageError(usage);
    return map;
}

} // namespace


CliOptions parseCommandLine(int argc, const char* const argv[]) {
    CliOptions options;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        std::string name;
        std::optional<std::string> inlineValue;

        if (arg.size() > 2 && arg.compare(0, 2, "--") == 0) {
            name = arg.substr(2);
            size_t equals = name.find('=');
            if (equals != std::string::npos) {
                inlineValue = name.substr(equals + 1);
                name.erase(equals);
            }
        } else if (arg.size() == 2 && arg[0] == '-') {
            switch (arg[1]) {
            case 't': name = "top"; break;
            case 'b': name = "bottom"; break;
            case 'o': name = "output"; break;
            case 's': name = "settings"; break;
            case 'h': name = "help"; break;
            default: throw UsageError("Unknown option " + arg);
            }
        } else {
            throw UsageError("Unexpected argument \"" + arg + "\"");
        }

        if (name == "help" || name == "version") {
            if (inlineValue)
                throw UsageError("--" + name + " does not take a value");
            (name == "help" ? options.help : options.version) = true;
            continue;
        }
        if (name == "split" || name == "mask" || name == "isometric" || name == "watch" || name == "unity") {
            if (inlineValue)
                throw UsageError("--" + name + " does not take a value");
            (name == "split"     ? options.split
             : name == "mask"    ? options.mask
             : name == "watch"   ? options.watch
             : name == "unity"   ? options.unity
                                 : options.isometric) = true;
            continue;
        }

        auto value = [&]() -> std::string {
            if (inlineValue)
                return *inlineValue;
            if (i + 1 >= argc)
                throw UsageError("Option " + arg + " needs a value");
            return argv[++i];
        };

        if (name == "top") {
            options.top = value();
        } else if (name == "bottom") {
            options.bottom = value();
        } else if (name == "output") {
            options.output = value();
        } else if (name == "settings") {
            options.settingsFile = value();
        } else if (name == "write-settings") {
            options.writeSettings = value();
        } else if (name == "layout") {
            std::string text = value();
            options.hex = text == "hex";
            std::optional<Layout> layout = options.hex ? std::optional<Layout>(Layout::Dual) : findLayout(text);
            if (!layout) {
                std::string names;
                for (const LayoutInfo& info : layouts())
                    names += std::string(names.empty() ? "" : ", ") + info.name;
                throw UsageError("--layout must be one of " + names + ", hex, not \"" + text + "\"");
            }
            options.layout = *layout;
        } else if (name == "preview") {
            options.preview = value();
        } else if (name == "count" || name == "variants") {
            std::string text = value();
            std::istringstream in(text);
            int count;
            if (!(in >> count) || !(in >> std::ws).eof() || count < 1)
                throw UsageError("--" + name + " needs a whole number of at least 1, not \"" + text + "\"");
            (name == "count" ? options.count : options.variants) = count;
        } else if (name == "colors") {
            std::string text = value();
            std::istringstream in(text);
            int colors;
            if (!(in >> colors) || !(in >> std::ws).eof() || colors < 2 || colors > 256)
                throw UsageError("--colors needs a whole number from 2 to 256, not \"" + text + "\"");
            options.colors = colors;
        } else if (name == "check") {
            options.check = value();
        } else if (name == "batch") {
            options.batch = value();
        } else if (name == "atlas") {
            options.atlas = value();
        } else if (name == "iso-width") {
            std::string text = value();
            std::istringstream in(text);
            int width;
            if (!(in >> width) || !(in >> std::ws).eof() || width < 4 || width % 4 != 0)
                throw UsageError("--iso-width needs a multiple of 4, not \"" + text + "\"");
            options.isoWidth = width;
            options.isometric = true;
        } else if (name == "palette") {
            options.palette = value();
        } else if (name == "map") {
            options.maps.push_back(parseMapOption(value()));
        } else if (name == "tiled") {
            options.tiled = value();
        } else if (name == "godot") {
            options.godot = value();
        } else if (name == "gamemaker") {
            options.gameMaker = value();
        } else if (name == "gml") {
            options.gml = value();
        } else if (name == "gml1") {
            options.gml1 = value();
        } else if (name == "gdscript") {
            options.gdscript = value();
        } else if (name == "godot-shader") {
            options.godotShader = value();
        } else if (name == "gm-shader") {
            options.gmShader = value();
        } else if (name == "glsl") {
            options.glsl = value();
        } else if (name == "top-height") {
            options.topHeight = value();
        } else if (name == "bottom-height") {
            options.bottomHeight = value();
        } else if (name == "terrain") {
            options.terrains.push_back(value());
        } else if (name == "heights") {
            options.heights = splitPaths(value());
        } else if (name == "json") {
            options.json = value();
        } else if (name == "ldtk") {
            options.ldtk = value();
        } else if (name == "level") {
            options.level = value();
        } else if (name == "level-out") {
            options.levelOut.push_back(value());
        } else if (name == "gamemaker-package") {
            options.gameMakerPackage = value();
        } else if (name == "godot-project") {
            options.godotProject = value();
        } else if (name == "tile-seed") {
            // "id=seed" pairs separated by commas
            const std::string text = value();
            std::istringstream in(text);
            std::string pair;
            if (text.empty() || text.back() == ',')
                throw UsageError("--tile-seed needs id=seed pairs, like 6=42,9=7, not \"" + text + "\"");
            while (std::getline(in, pair, ',')) {
                const size_t equals = pair.find('=');
                std::istringstream id(pair.substr(0, equals)), seed(equals == std::string::npos ? "" : pair.substr(equals + 1));
                int tile;
                uint64_t tileSeed;
                if (equals == std::string::npos || !(id >> tile) || !(id >> std::ws).eof() || pair[equals + 1] == '-' ||
                    !(seed >> tileSeed) || !(seed >> std::ws).eof())
                    throw UsageError("--tile-seed needs id=seed pairs, like 6=42,9=7, not \"" + text + "\"");
                options.tileSeeds[tile] = tileSeed;
            }
        } else if (name == "edge-texture") {
            options.edgeTexture = value();
        } else if (name == "cliff-texture") {
            options.cliffTexture = value();
        } else if (name == "depth") {
            std::string text = value();
            if (text == "8" || text == "16")
                options.depth = std::stoi(text);
            else
                throw UsageError("--depth must be 8 or 16, not \"" + text + "\"");
        } else if (name == "seed") {
            std::string text = value();
            std::istringstream in(text);
            uint64_t seed;
            if (text.empty() || text[0] == '-' || !(in >> seed) || !(in >> std::ws).eof())
                throw UsageError("--seed needs a non-negative whole number, not \"" + text + "\"");
            options.seed = seed;
        } else if (isSettingKey(name)) {
            options.settings.emplace_back(name, value());
        } else {
            throw UsageError("Unknown option " + arg);
        }
    }
    return options;
}

} // namespace ct

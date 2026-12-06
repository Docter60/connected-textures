/**
 * @file Package.cpp
 *
 * Package implementation file
 */
#include "Package.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <stdexcept>

#include "ExportDetail.h"
#include "Scripts.h"
#include "miniz.h"

namespace ct {

using namespace detail;

namespace {

/** A GML identifier: letters, digits and '_', not starting with a digit */
std::string gmlName(const std::string& text) {
    std::string out;
    for (unsigned char c : text)
        out += std::isalnum(c) ? (char)c : '_';
    if (out.empty() || std::isdigit((unsigned char)out[0]))
        out = "t_" + out;
    return out;
}

/** {"name": ..., "path": ...}, GameMaker's reference to a resource */
std::string gmRef(const std::string& name, const std::string& path) {
    return "{\"name\":" + jsonString(name) + ",\"path\":" + jsonString(path) + "}";
}

/** A GameMaker Studio 2.3 sprite of one image: its .yy, and the image twice (frame and layer) */
void addSprite(std::vector<PackageFile>& files, const std::string& name, const Image& image, const std::string& folder) {
    const std::string dir = "sprites/" + name + "/", yy = dir + name + ".yy";
    const std::string frame = uuid("gm/sprite/" + name + "/frame"), layer = uuid("gm/sprite/" + name + "/layer");
    const std::string self = gmRef(name, yy);
    const std::string frameRef = gmRef(frame, yy), layerRef = gmRef(layer, yy);
    std::ostringstream out;
    out << "{\n"
        << "  \"bboxMode\": 0,\n  \"collisionKind\": 1,\n  \"type\": 0,\n  \"origin\": 0,\n"
        << "  \"preMultiplyAlpha\": false,\n  \"edgeFiltering\": false,\n  \"collisionTolerance\": 0,\n"
        << "  \"swfPrecision\": 2.525,\n"
        << "  \"bbox_left\": 0,\n  \"bbox_right\": " << image.width - 1 << ",\n  \"bbox_top\": 0,\n  \"bbox_bottom\": "
        << image.height - 1 << ",\n"
        << "  \"HTile\": false,\n  \"VTile\": false,\n  \"For3D\": false,\n"
        << "  \"width\": " << image.width << ",\n  \"height\": " << image.height << ",\n"
        << "  \"textureGroupId\": " << gmRef("Default", "texturegroups/Default") << ",\n"
        << "  \"swatchColours\": null,\n  \"gridX\": 0,\n  \"gridY\": 0,\n"
        << "  \"frames\": [\n"
        << "    {\"compositeImage\":{\"FrameId\":" << frameRef << ",\"LayerId\":null,\"resourceVersion\":\"1.0\",\"name\":\"\","
        << "\"tags\":[],\"resourceType\":\"GMSpriteBitmap\"},\"images\":[{\"FrameId\":" << frameRef << ",\"LayerId\":"
        << layerRef << ",\"resourceVersion\":\"1.0\",\"name\":\"\",\"tags\":[],\"resourceType\":\"GMSpriteBitmap\"}],"
        << "\"parent\":" << self << ",\"resourceVersion\":\"1.0\",\"name\":" << jsonString(frame)
        << ",\"tags\":[],\"resourceType\":\"GMSpriteFrame\"}\n"
        << "  ],\n"
        << "  \"sequence\": {\n"
        << "    \"spriteId\": " << self << ",\n"
        << "    \"timeUnits\": 1,\n    \"playback\": 1,\n    \"playbackSpeed\": 30.0,\n    \"playbackSpeedType\": 0,\n"
        << "    \"autoRecord\": true,\n    \"volume\": 1.0,\n    \"length\": 1.0,\n"
        << "    \"events\": {\"Keyframes\":[],\"resourceVersion\":\"1.0\",\"resourceType\":\"KeyframeStore<MessageEventKeyframe>\"},\n"
        << "    \"moments\": {\"Keyframes\":[],\"resourceVersion\":\"1.0\",\"resourceType\":\"KeyframeStore<MomentsEventKeyframe>\"},\n"
        << "    \"tracks\": [\n"
        << "      {\"name\":\"frames\",\"spriteId\":null,\"keyframes\":{\"Keyframes\":[{\"id\":"
        << jsonString(uuid("gm/sprite/" + name + "/key")) << ",\"Key\":0.0,\"Length\":1.0,\"Stretch\":false,"
        << "\"Disabled\":false,\"IsCreationKey\":false,\"Channels\":{\"0\":{\"Id\":" << frameRef
        << ",\"resourceVersion\":\"1.0\",\"resourceType\":\"SpriteFrameKeyframe\"}},\"resourceVersion\":\"1.0\","
        << "\"resourceType\":\"Keyframe<SpriteFrameKeyframe>\"}],\"resourceVersion\":\"1.0\","
        << "\"resourceType\":\"KeyframeStore<SpriteFrameKeyframe>\"},\"trackColour\":0,\"inheritsTrackColour\":true,"
        << "\"builtinName\":0,\"traits\":0,\"interpolation\":1,\"tracks\":[],\"events\":[],\"modifiers\":[],"
        << "\"isCreationTrack\":false,\"resourceVersion\":\"1.0\",\"tags\":[],\"resourceType\":\"GMSpriteFramesTrack\"}\n"
        << "    ],\n"
        << "    \"visibleRange\": null,\n    \"lockOrigin\": false,\n    \"showBackdrop\": true,\n"
        << "    \"showBackdropImage\": false,\n    \"backdropImagePath\": \"\",\n    \"backdropImageOpacity\": 0.5,\n"
        << "    \"backdropWidth\": 1366,\n    \"backdropHeight\": 768,\n    \"backdropXOffset\": 0.0,\n"
        << "    \"backdropYOffset\": 0.0,\n    \"xorigin\": 0,\n    \"yorigin\": 0,\n    \"eventToFunction\": {},\n"
        << "    \"eventStubScript\": null,\n"
        << "    \"parent\": " << self << ",\n"
        << "    \"resourceVersion\": \"1.3\",\n    \"name\": " << jsonString(name) << ",\n    \"tags\": [],\n"
        << "    \"resourceType\": \"GMSequence\"\n"
        << "  },\n"
        << "  \"layers\": [\n"
        << "    {\"visible\":true,\"isLocked\":false,\"blendMode\":0,\"opacity\":100.0,\"displayName\":\"default\","
        << "\"resourceVersion\":\"1.0\",\"name\":" << jsonString(layer) << ",\"tags\":[],\"resourceType\":\"GMImageLayer\"}\n"
        << "  ],\n"
        << "  \"parent\": " << gmRef(folder, "folders/" + folder + ".yy") << ",\n"
        << "  \"resourceVersion\": \"1.0\",\n  \"name\": " << jsonString(name) << ",\n  \"tags\": [],\n"
        << "  \"resourceType\": \"GMSprite\"\n"
        << "}\n";
    files.push_back({yy, out.str(), {}});
    files.push_back({dir + frame + ".png", "", image});
    files.push_back({dir + "layers/" + frame + "/" + layer + ".png", "", image});
}

void addScript(std::vector<PackageFile>& files, const std::string& name, const std::string& code) {
    const std::string dir = "scripts/" + name + "/";
    files.push_back({dir + name + ".yy",
                     "{\n  \"isDnD\": false,\n  \"isCompatibility\": false,\n  \"parent\": " +
                         gmRef("Scripts", "folders/Scripts.yy") + ",\n  \"resourceVersion\": \"1.0\",\n  \"name\": " +
                         jsonString(name) + ",\n  \"tags\": [],\n  \"resourceType\": \"GMScript\"\n}\n",
                     {}});
    files.push_back({dir + name + ".gml", code, {}});
}

/** Godot's tile_map_data for cells (x, y, atlas column, atlas row) of source 0 */
std::string godotTileMapData(const std::vector<std::array<int, 4>>& cells) {
    std::ostringstream out;
    out << "PackedByteArray(0, 0";
    for (const std::array<int, 4>& cell : cells) {
        const int values[6] = {cell[0], cell[1], 0, cell[2], cell[3], 0};
        for (int v : values)
            out << ", " << (v & 0xff) << ", " << ((v >> 8) & 0xff);
    }
    return out.str() + ")";
}

} // namespace


std::vector<PackageFile> gameMakerPackage(const TileSet& set, Layout layout, const ExportInfo& info, const Image& sheet,
                                          const LevelGrid* level) {
    if (set.isometric)
        throw std::invalid_argument("GameMaker packages are for square tiles, not isometric ones");
    if (layout == Layout::RpgMaker || layout == Layout::RpgMakerXp)
        throw std::invalid_argument("RPG Maker autotiles are for RPG Maker; use another layout for GameMaker");
    const std::string base = gmlName(info.name);
    const std::string sprite = "spr_" + base, ground = "spr_" + base + "_ground", tiles = "ts_" + base,
                      object = "obj_" + base + "_demo";
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const SheetGrid grid = sheetGrid(set, layout);
    const bool corner = set.kind == TileKind::Corner;
    std::vector<PackageFile> files;

    addSprite(files, sprite, sheet, "Sprites");
    const int plain = plainTile(set, 0);
    const bool hasGround = plain != NO_TILE && set.has(plain);
    if (hasGround)
        addSprite(files, ground, set.image(plain), "Sprites");

    // The tile set, with its auto tiles in GameMaker's template order
    std::string autoTiles;
    if (layout == Layout::GameMaker || layout == Layout::GameMaker16) {
        const int count = set.layered ? set.terrains - 1 : 1;
        std::vector<std::string> lists(count);
        for (const SheetCell& cell : cells) {
            if (cell.frame != 0 || cell.variant != 0 || cell.id == NO_TILE || cell.id == BLOB_EMPTY)
                continue;
            std::string& list = lists[set.layered ? cell.id / BLOB_LAYER_STRIDE : 0];
            list += (list.empty() ? "" : ",") + std::to_string(tileIndex(cell, grid));
        }
        for (int a = 0; a < count; ++a)
            autoTiles += std::string(a ? ",\n    " : "\n    ") + "{\"tiles\":[" + lists[a] +
                         "],\"closed_edge\":false,\"resourceVersion\":\"1.0\",\"name\":" +
                         jsonString(set.layered ? gmlName(info.terrainName(a + 1)) : "autotile_1") +
                         ",\"tags\":[],\"resourceType\":\"GMAutoTileSet\"}";
        autoTiles += "\n  ";
    }
    const int tileCount = grid.columns * grid.rows;
    std::ostringstream frameData;
    for (int i = 0; i < tileCount; ++i)
        frameData << (i ? "," : "") << i;
    std::ostringstream tileSet;
    tileSet << "{\n"
            << "  \"spriteId\": " << gmRef(sprite, "sprites/" + sprite + "/" + sprite + ".yy") << ",\n"
            << "  \"tileWidth\": " << set.tileWidth << ",\n  \"tileHeight\": " << set.tileHeight << ",\n"
            << "  \"tilexoff\": " << info.padding << ",\n  \"tileyoff\": " << info.padding << ",\n"
            << "  \"tilehsep\": " << 2 * info.padding << ",\n  \"tilevsep\": " << 2 * info.padding << ",\n"
            << "  \"spriteNoExport\": true,\n"
            << "  \"textureGroupId\": " << gmRef("Default", "texturegroups/Default") << ",\n"
            << "  \"out_tilehborder\": 2,\n  \"out_tilevborder\": 2,\n  \"out_columns\": " << grid.columns << ",\n"
            << "  \"tile_count\": " << tileCount << ",\n"
            << "  \"autoTileSets\": [" << autoTiles << "],\n"
            << "  \"tileAnimationFrames\": [],\n  \"tileAnimationSpeed\": 15.0,\n"
            << "  \"tileAnimation\": {\"FrameData\":[" << frameData.str() << "],\"SerialiseFrameCount\":1},\n"
            << "  \"macroPageTiles\": {\"SerialiseWidth\":0,\"SerialiseHeight\":0,\"TileSerialiseData\":[]},\n"
            << "  \"parent\": " << gmRef("Tile Sets", "folders/Tile Sets.yy") << ",\n"
            << "  \"resourceVersion\": \"1.0\",\n  \"name\": " << jsonString(tiles) << ",\n  \"tags\": [],\n"
            << "  \"resourceType\": \"GMTileSet\"\n"
            << "}\n";
    files.push_back({"tilesets/" + tiles + "/" + tiles + ".yy", tileSet.str(), {}});

    // The place functions, and the level
    addScript(files, "scr_" + base + "_tiles", gmlScript(set, layout, base, info));
    const LevelGrid shown = level ? *level : previewGrid(set);
    addScript(files, "scr_" + base + "_level", gmlLevel(shown, base + "_level", false));

    // An object that draws the level: the plain lowest terrain under tile layers made in code
    const std::string dir = "objects/" + object + "/";
    std::ostringstream create;
    create << "/// Draws the level with the tile set " << tiles << " (generated by connected-textures).\n"
           << "/// Put this object in a room: the map starts at the object's position.\n"
           << "grid = " << base << "_level();\n"
           << "columns = ds_grid_width(grid)" << (corner ? " - 1" : "") << ";\n"
           << "rows = ds_grid_height(grid)" << (corner ? " - 1" : "") << ";\n"
           << (corner ? "// Corner tiles are drawn between the grid's points, so there is one fewer of them each way\n"
                      : "")
           << "tile_layers = [];\n";
    if (set.layered) {
        create << "// A tile layer per terrain above the lowest, each drawn over the ones below\n"
               << "for (var _t = 1; _t < " << set.terrains << "; _t++) {\n"
               << "    var _layer = layer_create(depth - _t);\n"
               << "    " << base << "_place(layer_tilemap_create(_layer, x, y, " << tiles << ", columns, rows), grid, _t);\n"
               << "    array_push(tile_layers, _layer);\n"
               << "}\n";
    } else {
        create << "var _layer = layer_create(depth - 1);\n"
               << base << "_place(layer_tilemap_create(_layer, x, y, " << tiles << ", columns, rows), grid);\n"
               << "array_push(tile_layers, _layer);\n";
    }
    std::ostringstream draw;
    if (hasGround) {
        draw << "// The plain " << info.terrainName(0) << " under the tile layers (GameMaker leaves the tile set's\n"
             << "// first tile empty, and some layouts have no plain tile)\n"
             << "for (var _j = 0; _j < rows; _j++) {\n"
             << "    for (var _i = 0; _i < columns; _i++) {\n"
             << "        draw_sprite(" << ground << ", 0, x + _i * " << set.tileWidth << ", y + _j * " << set.tileHeight
             << ");\n"
             << "    }\n"
             << "}\n";
    } else {
        draw << "// Nothing to draw under the tile layers\n";
    }
    const std::string cleanUp = "ds_grid_destroy(grid);\n"
                                "for (var _i = 0; _i < array_length(tile_layers); _i++) {\n"
                                "    layer_destroy(tile_layers[_i]);\n"
                                "}\n";
    auto event = [](int type) {
        return "{\"isDnD\":false,\"eventNum\":0,\"eventType\":" + std::to_string(type) +
               ",\"collisionObjectId\":null,\"resourceVersion\":\"1.0\",\"name\":\"\",\"tags\":[],\"resourceType\":\"GMEvent\"}";
    };
    std::ostringstream objectYy;
    objectYy << "{\n"
             << "  \"spriteId\": null,\n  \"solid\": false,\n  \"visible\": true,\n  \"spriteMaskId\": null,\n"
             << "  \"persistent\": false,\n  \"parentObjectId\": null,\n  \"physicsObject\": false,\n"
             << "  \"physicsSensor\": false,\n  \"physicsShape\": 1,\n  \"physicsGroup\": 1,\n  \"physicsDensity\": 0.5,\n"
             << "  \"physicsRestitution\": 0.1,\n  \"physicsLinearDamping\": 0.1,\n  \"physicsAngularDamping\": 0.1,\n"
             << "  \"physicsFriction\": 0.2,\n  \"physicsStartAwake\": true,\n  \"physicsKinematic\": false,\n"
             << "  \"physicsShapePoints\": [],\n"
             << "  \"eventList\": [\n    " << event(0) << ",\n    " << event(8) << ",\n    " << event(12) << "\n  ],\n"
             << "  \"properties\": [],\n  \"overriddenProperties\": [],\n"
             << "  \"parent\": " << gmRef("Objects", "folders/Objects.yy") << ",\n"
             << "  \"resourceVersion\": \"1.0\",\n  \"name\": " << jsonString(object) << ",\n  \"tags\": [],\n"
             << "  \"resourceType\": \"GMObject\"\n"
             << "}\n";
    files.push_back({dir + object + ".yy", objectYy.str(), {}});
    files.push_back({dir + "Create_0.gml", create.str(), {}});
    files.push_back({dir + "Draw_0.gml", draw.str(), {}});
    files.push_back({dir + "CleanUp_0.gml", cleanUp, {}});

    files.push_back({"metadata.json",
                     "{\n  \"package_id\": " + jsonString("connected_textures." + base) + ",\n  \"display_name\": " +
                         jsonString(info.name + " tiles") +
                         ",\n  \"version\": \"1.0.0\",\n  \"package_type\": \"asset\",\n  \"ide_version\": \"2.3.0.529\"\n}\n",
                     {}});
    return files;
}


std::vector<PackageFile> godotProject(const TileSet& set, Layout layout, const ExportInfo& info, const Image& sheet,
                                      const LevelGrid& level) {
    if (layout == Layout::RpgMaker || layout == Layout::RpgMakerXp)
        throw std::invalid_argument("RPG Maker autotiles are for RPG Maker; use another layout for Godot");
    const std::string name = fileSafe(info.name);
    ExportInfo resInfo = info;
    resInfo.image = "res://" + name + ".png";
    const std::vector<SheetCell> cells = sheetCells(set, layout);
    const bool dualGrid = set.kind == TileKind::Corner && !set.isometric;
    const int w = set.tileWidth, h = set.tileHeight;

    std::vector<PackageFile> files;
    files.push_back({name + ".png", "", sheet});
    files.push_back({name + ".tres", godotTileset(set, layout, resInfo), {}});

    // The frame-0, variant-0 sheet cell of a tile, and every placed tile's map cell
    auto cellOf = [&](int id, int variant) -> const SheetCell* {
        for (const SheetCell& cell : cells)
            if (cell.id == id && cell.variant == variant && cell.frame == 0)
                return &cell;
        if (id == BLOB_EMPTY)
            return nullptr; // the gamemaker layout has no plain tile: those cells stay empty
        throw std::invalid_argument("The level needs tile " + std::to_string(id) +
                                    ", which this layout leaves out; use another layout (dual has every corner tile)");
    };
    double left = 1e30, top = 1e30, right = -1e30, bottom = -1e30;
    auto extend = [&](double x, double y) {
        left = std::min(left, x);
        top = std::min(top, y);
        right = std::max(right, x);
        bottom = std::max(bottom, y);
    };

    std::ostringstream scene;
    if (dualGrid) {
        // The world layer holds each point's plain tile; the script draws the tiles between them
        std::vector<std::array<int, 4>> world;
        for (size_t y = 0; y < level.size(); ++y) {
            for (size_t x = 0; x < level[y].size(); ++x) {
                const SheetCell* cell = cellOf(plainTile(set, levelTerrain(level[y][x])), 0);
                world.push_back({(int)x, (int)y, cell->column, cell->row});
                extend((double)x * w, (double)y * h);
            }
        }
        files.push_back({name + ".gd", godotScript(set, layout, resInfo), {}});
        scene << "[gd_scene load_steps=3 format=3]\n\n"
              << "[ext_resource type=\"TileSet\" path=\"res://" << name << ".tres\" id=\"1_tiles\"]\n"
              << "[ext_resource type=\"Script\" path=\"res://" << name << ".gd\" id=\"2_script\"]\n\n"
              << "[node name=\"Main\" type=\"Node2D\"]\n\n"
              << "[node name=\"World\" type=\"TileMapLayer\" parent=\".\"]\n"
              << "visible = false\n"
              << "tile_map_data = " << godotTileMapData(world) << "\n"
              << "tile_set = ExtResource(\"1_tiles\")\n\n"
              << "[node name=\"Tiles\" type=\"TileMapLayer\" parent=\".\" node_paths=PackedStringArray(\"world\")]\n"
              << "tile_set = ExtResource(\"1_tiles\")\n"
              << "script = ExtResource(\"2_script\")\n"
              << "world = NodePath(\"../World\")\n";
    } else {
        const MapTiles tiles = mapTiles(set, level);
        scene << "[gd_scene load_steps=2 format=3]\n\n"
              << "[ext_resource type=\"TileSet\" path=\"res://" << name << ".tres\" id=\"1_tiles\"]\n\n"
              << "[node name=\"Main\" type=\"Node2D\"]\n";
        for (size_t l = 0; l < tiles.layers.size(); ++l) {
            std::vector<std::array<int, 4>> placed;
            for (int row = 0; row < tiles.rows; ++row) {
                for (int column = 0; column < tiles.columns; ++column) {
                    const MapTile& tile = tiles.layers[l][(size_t)(row * tiles.columns + column)];
                    if (tile.id == NO_TILE)
                        continue;
                    const SheetCell* cell = cellOf(tile.id, tile.variant);
                    if (!cell)
                        continue;
                    int x = column, y = row;
                    double cx = (column + 0.5) * w, cy = (row + 0.5) * h;
                    if (set.isometric) {
                        const int across = column - row;
                        x = across >= 0 ? across / 2 : -((-across + 1) / 2);
                        y = column + row;
                        cx = (x + 0.5 + (y & 1) * 0.5) * w;
                        cy = (y + 1) * 0.5 * h;
                    }
                    placed.push_back({x, y, cell->column, cell->row});
                    extend(cx - w / 2.0, cy - h / 2.0);
                    extend(cx + w / 2.0, cy + h / 2.0);
                }
            }
            scene << "\n[node name=" << quoted(set.layered ? gmlName(info.terrainName((int)l)) : std::string("Tiles"))
                  << " type=\"TileMapLayer\" parent=\".\"]\n"
                  << "tile_map_data = " << godotTileMapData(placed) << "\n"
                  << "tile_set = ExtResource(\"1_tiles\")\n";
        }
    }
    // A camera that shows the whole level in Godot's default 1152 x 648 window
    const double zoom = std::min(1152.0 / std::max(1.0, right - left), 648.0 / std::max(1.0, bottom - top)) * 0.9;
    scene << "\n[node name=\"Camera\" type=\"Camera2D\" parent=\".\"]\n"
          << "position = Vector2(" << (left + right) / 2 << ", " << (top + bottom) / 2 << ")\n"
          << "zoom = Vector2(" << zoom << ", " << zoom << ")\n";
    files.push_back({"main.tscn", scene.str(), {}});

    files.push_back({"project.godot",
                     "; Generated by connected-textures\n"
                     "config_version=5\n\n"
                     "[application]\n\n"
                     "config/name=" + quoted(info.name + " tiles") + "\n"
                     "run/main_scene=\"res://main.tscn\"\n"
                     "config/features=PackedStringArray(\"4.3\")\n\n"
                     "[rendering]\n\n"
                     "textures/canvas_textures/default_texture_filter=0\n",
                     {}});
    return files;
}


std::string zipArchive(const std::vector<PackageFile>& files) {
    std::string out, directory;
    auto put16 = [](std::string& s, uint32_t v) {
        s += (char)(v & 0xff);
        s += (char)((v >> 8) & 0xff);
    };
    auto put32 = [&](std::string& s, uint32_t v) {
        put16(s, v & 0xffff);
        put16(s, v >> 16);
    };
    const uint32_t dosTime = 0, dosDate = (0u << 9) | (1u << 5) | 1u; // 1980-01-01, so archives are reproducible
    for (const PackageFile& file : files) {
        std::string data = file.text;
        if (!file.image.empty()) {
            const std::vector<unsigned char> png = encodePng(file.image);
            data.assign(png.begin(), png.end());
        }
        const uint32_t crc = (uint32_t)mz_crc32(MZ_CRC32_INIT, (const unsigned char*)data.data(), data.size());
        const uint32_t offset = (uint32_t)out.size();
        put32(out, 0x04034b50);
        put16(out, 10);       // version needed: 1.0
        put16(out, 0x0800);   // names are UTF-8
        put16(out, 0);        // stored
        put16(out, dosTime);
        put16(out, dosDate);
        put32(out, crc);
        put32(out, (uint32_t)data.size());
        put32(out, (uint32_t)data.size());
        put16(out, (uint32_t)file.path.size());
        put16(out, 0);
        out += file.path;
        out += data;

        put32(directory, 0x02014b50);
        put16(directory, 20); // made by: 2.0
        put16(directory, 10);
        put16(directory, 0x0800);
        put16(directory, 0);
        put16(directory, dosTime);
        put16(directory, dosDate);
        put32(directory, crc);
        put32(directory, (uint32_t)data.size());
        put32(directory, (uint32_t)data.size());
        put16(directory, (uint32_t)file.path.size());
        put16(directory, 0);  // extra
        put16(directory, 0);  // comment
        put16(directory, 0);  // disk
        put16(directory, 0);  // internal attributes
        put32(directory, 0);  // external attributes
        put32(directory, offset);
        directory += file.path;
    }
    const uint32_t start = (uint32_t)out.size();
    out += directory;
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, (uint32_t)files.size());
    put16(out, (uint32_t)files.size());
    put32(out, (uint32_t)directory.size());
    put32(out, start);
    put16(out, 0);
    return out;
}

} // namespace ct

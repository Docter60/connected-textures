/**
 * @file Package.h
 *
 * Ready-made packages for engines: a GameMaker local package and a Godot project that use the
 * tile set, with a level to show it, and a zip writer for them
 */
#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "Image.h"
#include "Level.h"
#include "TileSet.h"

namespace ct {

/** A file of a package: its path inside it, and its text, or an image saved as PNG */
struct PackageFile {
    std::string path;
    std::string text;
    Image image; ///< if not empty, the file is this image as PNG
};

/**
 * A GameMaker local package (.yymps, for Tools > Import Local Package) for GameMaker Studio 2.3
 * and later: the sheet as a sprite, a tile set with its auto tiles (gamemaker and gamemaker16
 * layouts), the GML place functions (gmlScript), the level as a GML function (or a random map if
 * there is no level), and an object that draws the level with them when put in a room.
 * Animation frames are in the sheet but not set up as tile animations.
 *
 * @param sheet the sheet image (composeSheet, with info.padding)
 * @throws std::invalid_argument for isometric and RPG Maker sets
 */
std::vector<PackageFile> gameMakerPackage(const TileSet& set, Layout layout, const ExportInfo& info, const Image& sheet,
                                          const LevelGrid* level);

/**
 * A Godot 4.3+ project that shows the tile set: project.godot, the sheet, its TileSet resource,
 * and a main scene with the level (or the preview's map). Corner sets (square) are drawn as a
 * dual grid by the generated script over a layer of plain tiles you can paint in the editor;
 * blob and path sets are tiles you can repaint with Godot's terrains.
 *
 * @throws std::invalid_argument for RPG Maker sets
 */
std::vector<PackageFile> godotProject(const TileSet& set, Layout layout, const ExportInfo& info, const Image& sheet,
                                      const LevelGrid& level);

/** The files as a zip archive (stored, not compressed: the PNGs already are) */
std::string zipArchive(const std::vector<PackageFile>& files);

} // namespace ct

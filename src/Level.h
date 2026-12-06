/**
 * @file Level.h
 *
 * Levels: maps painted with terrains (in the web page, or written by hand), saved for engines
 * and editors as maps that use the tile set's files
 */
#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "TileSet.h"

namespace ct {

/**
 * A level: rows of characters as renderMap reads them, one per map point (corner tile sets) or
 * map cell (blob and path tile sets): '.' or ' ' for the lowest terrain, a digit for that terrain,
 * any other character for terrain 1
 */
using LevelGrid = std::vector<std::string>;

/**
 * Reads a level from text: a row per line; empty lines and lines starting with '#' are skipped
 *
 * @throws std::invalid_argument if the rows are not all the same length, or there are fewer than two
 */
LevelGrid parseLevel(const std::string& text);

/** The level as text for parseLevel: digits only, a row per line */
std::string levelText(const LevelGrid& level);

/** The terrain number of a level character */
int levelTerrain(char c);

/**
 * A Tiled map (.tmx) of the level, drawn with the tiles of the tile set file tilesetPath (.tsx,
 * relative to the map), as the preview draws it: a tile layer, or a layer per terrain for layered
 * sets
 *
 * @throws std::invalid_argument for RPG Maker layouts, and levels that need a tile the layout
 *         leaves out (the legacy layout has no diagonal tiles)
 */
std::string tiledMap(const TileSet& set, Layout layout, const ExportInfo& info, const LevelGrid& level,
                     const std::string& tilesetPath);

/**
 * A Godot 4.3+ scene (.tscn) with a TileMapLayer that draws the level (a layer per terrain for
 * layered sets) with the TileSet resource at tileSetPath (relative to the scene)
 *
 * @throws std::invalid_argument as for tiledMap
 */
std::string godotScene(const TileSet& set, Layout layout, const ExportInfo& info, const LevelGrid& level,
                       const std::string& tileSetPath);

/**
 * GML that makes a ds_grid of the level's terrain numbers, for the place function of gmlScript
 * or the script of gml1Script: a function <name>() for GameMaker Studio 2.3 and later, or a
 * GameMaker 1 script body
 */
std::string gmlLevel(const LevelGrid& level, const std::string& name, bool gm1);

} // namespace ct

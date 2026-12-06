/**
 * @file Check.h
 *
 * Checks a sheet against its description (the --json file): every pair of tiles that can lie side
 * by side in a map must join without a visible step where they touch. Useful after painting over
 * tiles in an image editor.
 */
#pragma once

#include <string>
#include <vector>

#include "Image.h"

namespace ct {

/** A tile of a sheet, as its JSON description gives it */
struct CheckTile {
    int index = 0;
    int x = 0, y = 0;
    int id = 0;
    int variant = 0;
    int frame = 0;
    int corners[4] = {0, 0, 0, 0}; ///< corner tiles
    int edges[4] = {0, 0, 0, 0};
    int terrain = 0;               ///< blob and path tiles
    int neighbours = 0;
    bool plain = false;
};

/** The parts of a sheet's JSON description that the check needs */
struct SheetDescription {
    std::string image;
    int imageWidth = 0, imageHeight = 0;
    int tileWidth = 0, tileHeight = 0;
    std::string kind;       ///< "corner", "blob" or "path"
    bool layered = false;
    bool isometric = false;
    int terrains = 2;
    std::vector<CheckTile> tiles;
};

/** Whether tile b can lie right of (across) or below tile a in a map */
bool tilesCanTouch(const SheetDescription& description, const CheckTile& a, const CheckTile& b, bool across);

/** Reads a sheet description written by --json (sheetJson) */
SheetDescription parseSheetDescription(const std::string& json);

/** Two tiles that do not join */
struct SeamProblem {
    const CheckTile* first = nullptr;  ///< left or upper
    const CheckTile* second = nullptr; ///< right or lower
    bool across = true;                ///< side by side; false: one above the other
    double step = 0.0;                 ///< mean difference where they touch, 0-255
    double expected = 0.0;             ///< mean difference between neighbouring pixels beside it
    double share = 0.0;                ///< share of the edge's pixels that jump
};

struct CheckReport {
    int pairs = 0;                       ///< pairs of tiles compared
    std::vector<SeamProblem> problems;   ///< worst first
};

/**
 * Compares every pair of tiles that can be neighbours in a map. A pair fails when the pixels
 * where they touch differ much more than the neighbouring pixels on each side do: in more than a
 * tenth of the edge, by more than `tolerance` (0-255) beyond three times that.
 */
CheckReport checkSheet(const Image& sheet, const SheetDescription& description, double tolerance = 24.0);

} // namespace ct

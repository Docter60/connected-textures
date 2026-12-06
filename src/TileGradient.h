/**
 * @file TileGradient.h
 *
 * Generates the blend gradient for one connected tile.
 *
 * A tile is described by which of its four corners belong to the top texture (a "corner mask").
 * Wherever a tile edge runs between a top corner and a bottom corner, the seam crosses that edge
 * at distance `seam` from the top corner. Every tile that shares the edge uses the same crossing,
 * and the seam's random wobble fades to zero near tile edges, so any two tiles whose shared
 * corners agree line up exactly.
 */
#pragma once

#include <cstdint>
#include <algorithm>
#include <random>
#include <string>
#include <vector>

namespace ct {

/**
 * Corner bits of a tile mask. A set bit means that corner is the top texture.
 */
enum CornerBit : unsigned {
    CORNER_TL = 1,
    CORNER_TR = 2,
    CORNER_BL = 4,
    CORNER_BR = 8,
};

/** Number of distinct corner masks, and so of tiles in a complete set */
constexpr int TILE_COUNT = 16;

/** How the random seam is shaped */
enum class CurveStyle {
    Walk,    ///< random walk: jagged, like the original program
    Wave,    ///< a few summed sine waves: smooth and rolling
    Fractal, ///< layered smooth noise: large bends with finer detail on top
};

/** For the two diagonal tiles, which texture stays connected across the tile */
enum class DiagonalConnect {
    Top,
    Bottom,
};


/**
 * Gradient settings. Lengths are fractions of the tile size, so one set of settings works for
 * any tile size; for non-square tiles they scale with each axis.
 */
struct GradientParams {
    int width = 0;            ///< tile width in pixels
    int height = 0;           ///< tile height in pixels
    double seam = 0.5;        ///< where seams cross tile edges, measured from the top-texture corner
    double blend = 0.08;      ///< distance from the seam at which blending reaches the pure texture; 0 = hard edge
    double roughness = 0.09;  ///< typical deviation of the seam from a smooth line or arc
    int samples = 0;          ///< seam samples across one tile length; 0 picks one per pixel
    CurveStyle style = CurveStyle::Walk;
    int waves = 4;            ///< number of sine waves summed for CurveStyle::Wave
    /**
     * Size of the seam's wiggles. Walk: distance between random steps, with smooth curves in
     * between (0 = a step every sample). Fractal: wavelength of the largest layer (0 = a quarter
     * tile). Not used by Wave, whose wiggles are set by `waves`.
     */
    double scale = 0.0;
    int octaves = 4;          ///< number of noise layers for CurveStyle::Fractal, each half the size
    DiagonalConnect diagonals = DiagonalConnect::Top;
    /**
     * Largest distance of any seam crossing from `seam` (see TileSpec), so validation can check
     * that every crossing leaves room for the blend
     */
    double spread = 0.0;
    /**
     * Distance from the seam that decorations reach; seams keep this far from the tile edges they
     * do not cross, like the blend, and Gradient::distance covers it
     */
    double reach = 0.0;
    /**
     * Height of a cliff wall below the top texture. Seams then cross tile edges straight for a
     * while, and keep the wall's height farther from the bottom edge, so walls line up too.
     */
    double cliff = 0.0;
    /**
     * Animation phase in [0, 1), or negative for a still tile. Animated seams move smoothly
     * through a loop of phases, keeping their crossings.
     */
    double phase = -1.0;
    /** Fill Gradient::distance */
    bool signedDistance = false;
    /** For testing: compute seam distances by brute force instead of the fast method */
    bool referenceDistance = false;
};


/** Tile edges, in the order of TileSpec::crossings */
enum Edge : int {
    EDGE_TOP = 0,
    EDGE_RIGHT = 1,
    EDGE_BOTTOM = 2,
    EDGE_LEFT = 3,
};


/**
 * The corners and seam crossings of one tile. Where an edge runs between a top and a bottom
 * corner, the seam crosses it at `crossings[edge]` (in tile lengths) from the top corner. Tiles
 * that share an edge must agree on its crossing.
 */
struct TileSpec {
    unsigned mask = 0;
    double crossings[4] = {0.5, 0.5, 0.5, 0.5};
};

/** A tile whose seams all cross at `seam` */
TileSpec uniformTile(unsigned mask, double seam);


/**
 * Checks params and adjusts values that would break seamless tiling
 *
 * @return warnings describing any adjustments
 * @throws std::invalid_argument if params cannot produce a valid tile set
 */
std::vector<std::string> validateParams(GradientParams& params);


/**
 * Per-pixel weight of the bottom texture for one tile: 0 = pure top, 1 = pure bottom
 */
struct Gradient {
    int width = 0;
    int height = 0;
    std::vector<float> weights;
    /**
     * With GradientParams::signedDistance: distance to the nearest seam in tile lengths, negative
     * on the top side, capped at the larger of blend and reach (exact sign beyond)
     */
    std::vector<float> distance;

    float at(int x, int y) const { return weights[(size_t)y * width + x]; }
};


/**
 * Generates the gradient for the tile with the given corner mask
 *
 * @param mask combination of CornerBit values
 * @param params validated gradient settings
 * @param rng random source for the seam shape
 */
Gradient generateGradient(unsigned mask, const GradientParams& params, std::mt19937_64& rng);

/**
 * Adds irregular round patches of the other texture inside a tile, away from its edges, so plain
 * tiles vary: patches of bottom texture (weight 1) if `bottom`, else of top texture. Updates the
 * signed distances too, if the gradient has them.
 *
 * @param count number of patches
 * @param size largest patch diameter, in tile lengths
 * @throws std::invalid_argument if a patch of that size does not fit inside the margins
 */
void addPatches(Gradient& g, const GradientParams& params, int count, double size, bool bottom, std::mt19937_64& rng);


/**
 * Where seams would rather run: a cost for every pixel of the tile (0 = cheap, 1 = dear), for
 * example the height of the textures, so seams follow their cracks and gaps and leave stones and
 * tufts whole
 */
struct SeamGuide {
    int width = 0;
    int height = 0;
    std::vector<float> cost;
    /** How much the cost matters, from 0 (random seams) to 1 (only the cost and smoothness) */
    double strength = 0.0;

    float at(double x, double y) const {
        const int px = std::clamp((int)(x * width), 0, width - 1), py = std::clamp((int)(y * height), 0, height - 1);
        return cost[(size_t)py * width + px];
    }
};


/**
 * Generates the gradient for a tile with the given corners and seam crossings. With a guide,
 * seams keep their crossings but wander where the guide's cost is low.
 */
Gradient generateGradient(const TileSpec& spec, const GradientParams& params, std::mt19937_64& rng,
                          const SeamGuide* guide = nullptr);


/**
 * Creates the random generator for one tile, so results depend only on the seed and the tile,
 * not on thread scheduling or the standard library
 */
std::mt19937_64 tileRng(uint64_t seed, unsigned mask);

} // namespace ct

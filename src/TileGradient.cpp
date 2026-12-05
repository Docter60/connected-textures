/**
 * @file TileGradient.cpp
 *
 * TileGradient implementation file
 *
 * All geometry is done in "tile space": the tile is the unit square [0,1] x [0,1] with y pointing
 * down. Pixel (x, y) has its centre at ((x + 0.5) / width, (y + 0.5) / height).
 */
#include "TileGradient.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace ct {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double HALF_PI = PI / 2.0;

enum class Material { Top, Bottom };

struct Vec2 {
    double x = 0.0, y = 0.0;
};

Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }


/** Distance from p to the segment a-b */
double segmentDistance(Vec2 p, Vec2 a, Vec2 b) {
    Vec2 ab = b - a;
    Vec2 ap = p - a;
    double len2 = dot(ab, ab);
    double t = len2 > 0.0 ? std::clamp(dot(ap, ab) / len2, 0.0, 1.0) : 0.0;
    Vec2 closest{a.x + ab.x * t, a.y + ab.y * t};
    Vec2 d = p - closest;
    return std::sqrt(dot(d, d));
}


double smoothstep(double edge0, double edge1, double x) {
    double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}


/** Uniform value in [0, 1) from the 53 high bits; fully specified, unlike std distributions */
double uniform01(std::mt19937_64& rng) {
    return (double)(rng() >> 11) * (1.0 / 9007199254740992.0);
}


/** Standard normal value via Box-Muller; std::normal_distribution's algorithm varies by library */
double standardNormal(std::mt19937_64& rng) {
    double u1 = 1.0 - uniform01(rng); // (0, 1], keeps log finite
    double u2 = uniform01(rng);
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * PI * u2);
}


/** Brownian bridge of n values: a random walk pinned to zero at both ends, expected RMS rms */
std::vector<double> brownianBridge(int n, double rms, std::mt19937_64& rng) {
    // The bridge's variance averaged over the curve is sigma^2 * (n - 1) / 6
    std::vector<double> values(n, 0.0);
    double sigma = rms * std::sqrt(6.0 / (n - 1));
    for (int i = 1; i < n; ++i)
        values[i] = values[i - 1] + sigma * standardNormal(rng);
    double end = values[n - 1];
    for (int i = 0; i < n; ++i)
        values[i] -= end * i / (n - 1);
    return values;
}


/** Value of a Catmull-Rom spline through points at parameter t in [0, 1] */
double catmullRom(const std::vector<double>& points, double t) {
    const int last = (int)points.size() - 1;
    double f = std::clamp(t, 0.0, 1.0) * last;
    int i = std::min((int)f, last - 1);
    double u = f - i;
    double p0 = points[std::max(i - 1, 0)], p1 = points[i], p2 = points[i + 1], p3 = points[std::min(i + 2, last)];
    return 0.5 * (2.0 * p1 + (p2 - p0) * u + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * u * u +
                  (3.0 * (p1 - p2) + p3 - p0) * u * u * u);
}


/** Subtracts the straight line from the first to the last value, so both ends are zero */
void pinEnds(std::vector<double>& values) {
    const int n = (int)values.size();
    double start = values[0], end = values[n - 1];
    for (int i = 0; i < n; ++i)
        values[i] -= start + (end - start) * i / (n - 1);
}


/**
 * Random offsets for n evenly spaced samples along a curve of the given length (in tiles), zero
 * at both ends, with an RMS of about rms
 */
std::vector<double> seamNoise(int n, double rms, double length, const GradientParams& params, std::mt19937_64& rng) {
    std::vector<double> offsets(n, 0.0);
    if (rms <= 0.0)
        return offsets;

    if (params.style == CurveStyle::Walk) {
        int steps = params.scale > 0.0 ? std::max(2, (int)std::lround(length / params.scale)) : n - 1;
        if (steps >= n - 1)
            return brownianBridge(n, rms, rng);
        // A coarser walk, smoothly interpolated
        std::vector<double> control = brownianBridge(steps + 1, rms, rng);
        for (int i = 0; i < n; ++i)
            offsets[i] = catmullRom(control, (double)i / (n - 1));
        return offsets;
    }

    if (params.style == CurveStyle::Wave) {
        // Sum of sine waves with half-periods that fit the curve; amplitude falls off as 1/k
        double power = 0.0;
        std::vector<double> phases(params.waves);
        for (int k = 1; k <= params.waves; ++k) {
            phases[k - 1] = 2.0 * PI * uniform01(rng);
            power += 0.5 / (double)(k * k);
        }
        double scale = rms / std::sqrt(power);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / (n - 1);
            double v = 0.0;
            for (int k = 1; k <= params.waves; ++k)
                v += std::sin(PI * k * t + phases[k - 1]) / k;
            offsets[i] = scale * v;
        }
        pinEnds(offsets);
        return offsets;
    }

    // Fractal: octaves of smoothly interpolated random values, each half the wavelength and
    // half the amplitude of the one before, scaled to the requested RMS
    double wavelength = params.scale > 0.0 ? params.scale : 0.25;
    double amplitude = 1.0;
    for (int octave = 0; octave < params.octaves; ++octave, wavelength *= 0.5, amplitude *= 0.5) {
        int cells = std::max(1, (int)std::ceil(length / wavelength));
        std::vector<double> lattice(cells + 1);
        for (double& v : lattice)
            v = 2.0 * uniform01(rng) - 1.0;
        for (int i = 0; i < n; ++i) {
            double f = (double)i / (n - 1) * cells;
            int j = std::min((int)f, cells - 1);
            double u = f - j;
            u = u * u * u * (u * (u * 6.0 - 15.0) + 10.0); // smootherstep
            offsets[i] += amplitude * (lattice[j] * (1.0 - u) + lattice[j + 1] * u);
        }
    }
    pinEnds(offsets);
    double sum = 0.0;
    for (double v : offsets)
        sum += v * v;
    double actual = std::sqrt(sum / n);
    if (actual > 0.0)
        for (double& v : offsets)
            v *= rms / actual;
    return offsets;
}


/**
 * A seam inside one tile: a line from one edge to the opposite edge, or an arc around a corner.
 * The canonical (noise-free) shape is perturbed by per-sample offsets, perpendicular to the line
 * or radial for the arc.
 *
 * A line runs at `a` across the tile where it leaves its first edge and at `b` where it reaches
 * the opposite one, easing between them so that it meets both edges at a right angle. An arc
 * leaves the horizontal edge at `p` from its corner and the vertical edge at `q`: a circle when
 * they are equal, otherwise an ellipse. With `straight` above zero, both shapes run straight out
 * of the edges for that distance before bending.
 */
struct Curve {
    bool isArc = false;
    bool horizontal = false; ///< line: runs from the left edge to the right edge, offsets along y
    bool insideLow = false;  ///< line: the inside region has a smaller coordinate than the line
    double a = 0.0, b = 0.0; ///< line: canonical coordinate at both ends
    Vec2 corner;             ///< arc: the corner it curves around
    double p = 0.0, q = 0.0; ///< arc: crossing distances from the corner along the horizontal and vertical edges
    double straight = 0.0;
    Material inside = Material::Top;
    std::vector<double> offsets;
    std::vector<Vec2> points;
    double minOffset = 0.0, maxOffset = 0.0; ///< range of offsets, set by perturbCurve
    // Arc samples that are not a circle: angle from the corner and canonical radius of each
    std::vector<double> angles, radii;
    double minRadius = 0.0, maxRadius = 0.0; ///< range of radius + offset, set by perturbCurve

    bool isCircle() const { return isArc && p == q && straight == 0.0; }

    double ellipseLength() const {
        double rx = p - straight, ry = q - straight; // Ramanujan's approximation, quartered
        return 0.25 * PI * (3.0 * (rx + ry) - std::sqrt((3.0 * rx + ry) * (rx + 3.0 * ry)));
    }

    double length() const {
        if (!isArc)
            return 1.0;
        return isCircle() ? HALF_PI * p : 2.0 * straight + ellipseLength();
    }

    /** Canonical coordinate of a line at parameter t */
    double lineBase(double t) const {
        if (a == b)
            return a;
        double ease = straight > 0.0 ? smoothstep(straight, 1.0 - straight, t) : smoothstep(0.0, 1.0, t);
        return a + (b - a) * ease;
    }

    /** Canonical point of an arc at parameter t, relative to the corner, as distances along the edges */
    Vec2 arcBase(double t) const {
        if (isCircle())
            return {p * std::cos(t * HALF_PI), p * std::sin(t * HALF_PI)};
        double ellipse = ellipseLength(), total = 2.0 * straight + ellipse, s = t * total;
        if (s <= straight)
            return {p, s};
        if (s >= straight + ellipse)
            return {total - s, q};
        double angle = (s - straight) / ellipse * HALF_PI;
        return {straight + (p - straight) * std::cos(angle), straight + (q - straight) * std::sin(angle)};
    }

    /** Distance of the canonical point at t from the nearest edge the curve crosses */
    double edgeDistance(double t) const {
        if (!isArc)
            return std::min(t, 1.0 - t);
        Vec2 base = arcBase(t);
        return std::min(base.x, base.y);
    }

    /** Tile-space point at distance `radius` from the corner in the direction (c, s) */
    Vec2 arcPoint(double c, double s, double radius) const {
        double dx = corner.x == 0.0 ? 1.0 : -1.0;
        double dy = corner.y == 0.0 ? 1.0 : -1.0;
        return {corner.x + dx * radius * c, corner.y + dy * radius * s};
    }

    /** Offset at curve parameter t in [0, 1] */
    double offsetAt(double t) const {
        double f = std::clamp(t, 0.0, 1.0) * (offsets.size() - 1);
        size_t i = std::min((size_t)f, offsets.size() - 2);
        double frac = f - (double)i;
        return offsets[i] * (1.0 - frac) + offsets[i + 1] * frac;
    }

    /** Radius plus offset of a non-circular arc in the direction `angle` */
    double radiusAt(double angle) const {
        size_t i = std::upper_bound(angles.begin(), angles.end(), angle) - angles.begin();
        if (i == 0)
            return radii.front() + offsets.front();
        if (i >= angles.size())
            return radii.back() + offsets.back();
        double span = angles[i] - angles[i - 1];
        double frac = span > 0.0 ? (angle - angles[i - 1]) / span : 0.0;
        return (radii[i - 1] + offsets[i - 1]) * (1.0 - frac) + (radii[i] + offsets[i]) * frac;
    }

    bool contains(Vec2 pt) const {
        if (isArc) {
            double x = std::abs(pt.x - corner.x);
            double y = std::abs(pt.y - corner.y);
            double r2 = x * x + y * y;
            if (isCircle()) {
                double low = std::max(0.0, p + minOffset), high = p + maxOffset;
                if (r2 < low * low)
                    return true;
                if (r2 >= high * high)
                    return false;
                double t = std::atan2(y, x) / HALF_PI;
                return std::sqrt(r2) < p + offsetAt(t);
            }
            if (r2 < minRadius * minRadius)
                return true;
            if (r2 >= maxRadius * maxRadius)
                return false;
            return std::sqrt(r2) < radiusAt(std::atan2(y, x));
        }
        double along = horizontal ? pt.x : pt.y;
        double across = horizontal ? pt.y : pt.x;
        double seam = lineBase(along) + offsetAt(along);
        return insideLow ? across < seam : across > seam;
    }
};


/** A line from crossing `a` on the first edge to `b` on the opposite one */
Curve makeLine(bool horizontal, double a, double b, bool insideLow, double straight) {
    Curve c;
    c.horizontal = horizontal;
    c.a = a;
    c.b = b;
    c.insideLow = insideLow;
    c.straight = straight;
    c.inside = Material::Top;
    return c;
}


/** An arc around a corner, crossing the horizontal edge at p and the vertical edge at q from it */
Curve makeArc(unsigned cornerBit, double p, double q, Material inside, double straight) {
    Curve c;
    c.isArc = true;
    c.corner = {(cornerBit == CORNER_TR || cornerBit == CORNER_BR) ? 1.0 : 0.0,
                (cornerBit == CORNER_BL || cornerBit == CORNER_BR) ? 1.0 : 0.0};
    c.p = p;
    c.q = q;
    c.inside = inside;
    c.straight = straight;
    return c;
}


/**
 * The canonical seams of a tile and the material outside all of them
 */
struct TileShape {
    Material outside = Material::Bottom;
    std::vector<Curve> curves;
};


/** The edges that meet at a corner: the horizontal one first, then the vertical one */
void cornerEdges(unsigned corner, int& horizontal, int& vertical) {
    horizontal = (corner == CORNER_TL || corner == CORNER_TR) ? EDGE_TOP : EDGE_BOTTOM;
    vertical = (corner == CORNER_TL || corner == CORNER_BL) ? EDGE_LEFT : EDGE_RIGHT;
}


TileShape tileShape(const TileSpec& spec, const GradientParams& params, double straight) {
    const unsigned mask = spec.mask & 15u;
    const double* c = spec.crossings;
    const unsigned corners[4] = {CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR};
    int topCount = 0;
    for (unsigned corner : corners)
        topCount += (mask & corner) ? 1 : 0;

    // An arc around `corner`: its crossings are measured from the top corner of each edge, so
    // from this corner if it is top texture, otherwise from the far end
    auto arc = [&](unsigned corner, Material inside) {
        int h, v;
        cornerEdges(corner, h, v);
        bool fromHere = (mask & corner) != 0;
        double p = fromHere ? c[h] : 1.0 - c[h];
        double q = fromHere ? c[v] : 1.0 - c[v];
        return makeArc(corner, p, q, inside, straight);
    };

    TileShape shape;
    switch (topCount) {
    case 0:
        shape.outside = Material::Bottom;
        break;
    case 4:
        shape.outside = Material::Top;
        break;
    case 1:
        // A quarter disc of top texture around the one top corner
        shape.outside = Material::Bottom;
        shape.curves.push_back(arc(mask, Material::Top));
        break;
    case 3:
        // A quarter disc of bottom texture around the one bottom corner
        shape.outside = Material::Top;
        shape.curves.push_back(arc(~mask & 15u, Material::Bottom));
        break;
    default:
        shape.outside = Material::Bottom;
        if (mask == (CORNER_TL | CORNER_TR))
            shape.curves.push_back(makeLine(true, c[EDGE_LEFT], c[EDGE_RIGHT], true, straight));
        else if (mask == (CORNER_BL | CORNER_BR))
            shape.curves.push_back(makeLine(true, 1.0 - c[EDGE_LEFT], 1.0 - c[EDGE_RIGHT], false, straight));
        else if (mask == (CORNER_TL | CORNER_BL))
            shape.curves.push_back(makeLine(false, c[EDGE_TOP], c[EDGE_BOTTOM], true, straight));
        else if (mask == (CORNER_TR | CORNER_BR))
            shape.curves.push_back(makeLine(false, 1.0 - c[EDGE_TOP], 1.0 - c[EDGE_BOTTOM], false, straight));
        else {
            // Diagonal: two opposite corners of each texture
            Material keep = params.diagonals == DiagonalConnect::Top ? Material::Top : Material::Bottom;
            shape.outside = keep;
            for (unsigned corner : corners) {
                bool isTop = (mask & corner) != 0;
                if (keep == Material::Top && !isTop)
                    shape.curves.push_back(arc(corner, Material::Bottom));
                else if (keep == Material::Bottom && isTop)
                    shape.curves.push_back(arc(corner, Material::Top));
            }
        }
        break;
    }
    return shape;
}


/** Seams keep at least this far from tile edges they do not cross */
double edgeMargin(const GradientParams& params) {
    const double pixel = 1.0 / std::min(params.width, params.height);
    return std::max({params.blend, params.reach, params.cliff}) + pixel;
}


/**
 * Adds noise to a canonical curve and builds its polyline.
 *
 * Two rules keep tiles seamless:
 * - Near the edges the curve crosses, the noise is exactly zero, so every tile sees the same
 *   straight crossing there (the band is wider than the blend distance).
 * - Elsewhere the curve stays at least the blend distance away from every tile edge, so the
 *   noisy part never influences pixels on the tile border.
 * With a cliff, the quiet band near crossings also covers the wall height, and the curve keeps
 * the wall height farther from the bottom edge, so walls never reach a tile border either.
 */
void perturbCurve(Curve& curve, const GradientParams& params, std::mt19937_64& rng, const SeamGuide* guide) {
    const double margin = edgeMargin(params);
    const double quiet = margin + params.cliff;
    const double ramp = std::max(margin, 0.15);
    const int perTile = params.samples > 0 ? params.samples - 1 : std::max(params.width, params.height);
    const int n = std::max(3, (int)std::lround(perTile * curve.length()) + 1);

    const double rms = params.roughness * std::sqrt(curve.length());
    curve.offsets = seamNoise(n, rms, curve.length(), params, rng);
    if (params.phase >= 0.0) {
        // Animation: blend two independent shapes around a circle, so the loop closes
        std::vector<double> other = seamNoise(n, rms, curve.length(), params, rng);
        double c = std::cos(2.0 * PI * params.phase), s = std::sin(2.0 * PI * params.phase);
        for (int i = 0; i < n; ++i)
            curve.offsets[i] = curve.offsets[i] * c + other[i] * s;
    }

    // Fade the noise out near the crossed edges
    std::vector<double> fade(n);
    for (int i = 0; i < n; ++i) {
        double t = (double)i / (n - 1);
        fade[i] = smoothstep(quiet, quiet + ramp, curve.edgeDistance(t));
        curve.offsets[i] *= fade[i];
    }

    // Canonical samples of non-circular arcs
    const bool circle = curve.isCircle();
    std::vector<Vec2> bases;
    if (curve.isArc && !circle) {
        bases.resize(n);
        curve.angles.resize(n);
        curve.radii.resize(n);
        for (int i = 0; i < n; ++i) {
            bases[i] = curve.arcBase((double)i / (n - 1));
            curve.radii[i] = std::sqrt(dot(bases[i], bases[i]));
            curve.angles[i] = std::atan2(bases[i].y, bases[i].x);
        }
    }

    // The allowed range of each sample's offset: the curve keeps `margin` from every tile edge
    // (and the cliff height from the bottom edge)
    const double bottomLimit = 1.0 - margin - params.cliff;
    auto offsetRange = [&](int i, double& lowOffset, double& highOffset) {
        double low, high, base; // allowed range of the radius (arc) or coordinate (line)
        if (curve.isArc) {
            double c, s;
            if (circle) {
                double angle = (double)i / (n - 1) * HALF_PI;
                c = std::cos(angle);
                s = std::sin(angle);
                base = curve.p;
            } else {
                base = curve.radii[i];
                c = bases[i].x / base;
                s = bases[i].y / base;
            }
            // Distances from the corner along each axis must stay within the tile's margins
            double lowY = margin, highY = 1.0 - margin;
            if (params.cliff > 0.0) {
                if (curve.corner.y == 0.0)
                    highY = bottomLimit;
                else
                    lowY = margin + params.cliff;
            }
            if (params.cliff > 0.0 || !circle) {
                low = std::max(c > 0.0 ? margin / c : 0.0, s > 0.0 ? lowY / s : 0.0);
                high = std::min(c > 0.0 ? (1.0 - margin) / c : HUGE_VAL, s > 0.0 ? highY / s : HUGE_VAL);
            } else {
                low = margin / std::min(c, s);
                high = (1.0 - margin) / std::max(c, s);
            }
        } else {
            base = curve.lineBase((double)i / (n - 1));
            low = margin;
            high = curve.horizontal && params.cliff > 0.0 ? bottomLimit : 1.0 - margin;
        }
        lowOffset = low - base;
        highOffset = high - base;
    };
    // The tile-space point of sample i moved by `offset`
    auto pointAt = [&](int i, double offset) {
        const double t = (double)i / (n - 1);
        if (!curve.isArc) {
            const double value = curve.lineBase(t) + offset;
            return curve.horizontal ? Vec2{t, value} : Vec2{value, t};
        }
        if (circle) {
            const double angle = t * HALF_PI;
            return curve.arcPoint(std::cos(angle), std::sin(angle), curve.p + offset);
        }
        return curve.arcPoint(bases[i].x / curve.radii[i], bases[i].y / curve.radii[i], curve.radii[i] + offset);
    };

    // Guided seams: the offsets that best trade the guide's cost against staying near the random
    // offsets and moving smoothly, found by dynamic programming over a pixel grid of offsets.
    // The offsets stay inside the fade envelope, so crossings are untouched.
    if (guide && guide->strength > 0.0 && !guide->cost.empty()) {
        const double step = 1.0 / std::max(params.width, params.height);
        const double range = std::clamp(3.0 * rms, 4.0 * step, 0.5);
        const int half = std::min((int)std::ceil(range / step), 60), k = 2 * half + 1;
        const int maxMove = 2; // grid steps between neighbouring samples (about one pixel apart)
        const double data = guide->strength, prior = 4.0 * (1.0 - guide->strength), smooth = 0.05;
        const double inf = std::numeric_limits<double>::infinity();
        std::vector<double> total((size_t)k, inf), next((size_t)k);
        std::vector<int> from((size_t)n * k, 0);
        for (int i = 0; i < n; ++i) {
            double lo, hi;
            offsetRange(i, lo, hi);
            const double envelope = fade[i] * range;
            for (int j = 0; j < k; ++j) {
                const double o = (j - half) * step;
                double cost = inf;
                if (std::abs(o) <= envelope + 1e-12 && o >= lo && o <= hi) {
                    const Vec2 p = pointAt(i, o);
                    const double pull = (o - curve.offsets[i]) / range;
                    cost = data * guide->at(p.x, p.y) + prior * pull * pull;
                }
                if (i == 0) {
                    next[j] = cost;
                    continue;
                }
                double best = inf;
                int bestFrom = j;
                for (int m = std::max(0, j - maxMove); m <= std::min(k - 1, j + maxMove); ++m) {
                    const double c = total[m] + smooth * std::abs(m - j);
                    if (c < best) {
                        best = c;
                        bestFrom = m;
                    }
                }
                next[j] = best + cost;
                from[(size_t)i * k + j] = bestFrom;
            }
            total.swap(next);
        }
        int j = half; // the last sample is at a crossing or in the middle of a corner: offset 0
        for (int i = n - 1; i >= 0; --i) {
            curve.offsets[i] = (j - half) * step;
            j = from[(size_t)i * k + j];
        }
    }

    // Scale the noise down if it would leave the allowed range anywhere
    double scale = 1.0;
    for (int i = 0; i < n; ++i) {
        const double offset = curve.offsets[i];
        if (offset == 0.0)
            continue;
        double lowOffset, highOffset;
        offsetRange(i, lowOffset, highOffset);
        const double limit = offset > 0.0 ? highOffset / offset : lowOffset / offset;
        scale = std::min(scale, std::max(0.0, limit));
    }

    curve.points.resize(n);
    curve.minOffset = curve.maxOffset = 0.0;
    curve.minRadius = HUGE_VAL;
    curve.maxRadius = 0.0;
    for (int i = 0; i < n; ++i) {
        curve.offsets[i] *= scale;
        curve.minOffset = std::min(curve.minOffset, curve.offsets[i]);
        curve.maxOffset = std::max(curve.maxOffset, curve.offsets[i]);
        curve.points[i] = pointAt(i, curve.offsets[i]);
        if (curve.isArc && !circle) {
            const double radius = curve.radii[i] + curve.offsets[i];
            curve.minRadius = std::min(curve.minRadius, radius);
            curve.maxRadius = std::max(curve.maxRadius, radius);
        }
    }
    if (curve.isArc && !circle) {
        // Interpolating between samples can dip a little below the smallest sample
        curve.minRadius = std::max(0.0, curve.minRadius - 1e-9);
        curve.maxRadius += 1e-9;
    }
}


struct Segment {
    Vec2 a, b;
    int first, last; ///< index range of the segments of the same curve
};


/**
 * Distance from every pixel centre to the nearest segment, capped at `cap`, by brute force:
 * each segment visits every pixel within `cap` of it. Exact, but slow when segments are short
 * compared with the cap. Kept as the reference for testing distanceField.
 */
std::vector<double> distanceFieldReference(const std::vector<Segment>& segments, int w, int h, double cap) {
    std::vector<double> distance((size_t)w * h, cap);
    for (const Segment& s : segments) {
        int x0 = std::max(0, (int)std::floor((std::min(s.a.x, s.b.x) - cap) * w - 0.5));
        int x1 = std::min(w - 1, (int)std::ceil((std::max(s.a.x, s.b.x) + cap) * w - 0.5));
        int y0 = std::max(0, (int)std::floor((std::min(s.a.y, s.b.y) - cap) * h - 0.5));
        int y1 = std::min(h - 1, (int)std::ceil((std::max(s.a.y, s.b.y) + cap) * h - 0.5));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                Vec2 p{(x + 0.5) / w, (y + 0.5) / h};
                double& d = distance[(size_t)y * w + x];
                d = std::min(d, segmentDistance(p, s.a, s.b));
            }
        }
    }
    return distance;
}


/**
 * Distance from every pixel centre to the nearest segment, capped at `cap`.
 *
 * Pixels next to the curve get exact distances. Every other pixel then learns, in a few raster
 * sweeps, which segments are nearest to its neighbours, and measures its exact distance to those
 * and the segments beside them. The cost is a few segment distances per pixel, independent of
 * the cap; the result matches the brute-force distance except, rarely, by a tiny amount.
 */
std::vector<double> distanceField(const std::vector<Segment>& segments, int w, int h, double cap) {
    const size_t count = (size_t)w * h;
    std::vector<double> distance(count, std::numeric_limits<double>::infinity());
    std::vector<int> nearest(count, -1);
    const double px = 1.0 / w, py = 1.0 / h;
    // Propagation stops a little beyond the cap; nothing farther away is needed
    const double limit = cap + 2.0 * std::max(px, py);

    auto measure = [&](size_t i, Vec2 p, int s) {
        double d = segmentDistance(p, segments[s].a, segments[s].b);
        if (d < distance[i]) {
            distance[i] = d;
            nearest[i] = s;
        }
    };

    // Seed: pixels within two pixels of each segment
    for (int s = 0; s < (int)segments.size(); ++s) {
        const Segment& seg = segments[s];
        int x0 = std::max(0, (int)std::floor(std::min(seg.a.x, seg.b.x) * w - 2.5));
        int x1 = std::min(w - 1, (int)std::ceil(std::max(seg.a.x, seg.b.x) * w + 1.5));
        int y0 = std::max(0, (int)std::floor(std::min(seg.a.y, seg.b.y) * h - 2.5));
        int y1 = std::min(h - 1, (int)std::ceil(std::max(seg.a.y, seg.b.y) * h + 1.5));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                measure((size_t)y * w + x, {(x + 0.5) * px, (y + 0.5) * py}, s);
    }

    // Try the segments nearest to neighbour q, and the segments either side of them
    auto relax = [&](int x, int y, int qx, int qy) {
        if (qx < 0 || qy < 0 || qx >= w || qy >= h)
            return;
        size_t q = (size_t)qy * w + qx;
        int s = nearest[q];
        if (s < 0 || distance[q] > limit)
            return;
        size_t i = (size_t)y * w + x;
        if (nearest[i] == s)
            return;
        Vec2 p{(x + 0.5) * px, (y + 0.5) * py};
        int from = std::max(segments[s].first, s - 2), to = std::min(segments[s].last, s + 2);
        for (int t = from; t <= to; ++t)
            measure(i, p, t);
    };

    for (int round = 0; round < 2; ++round) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                relax(x, y, x - 1, y);
                relax(x, y, x - 1, y - 1);
                relax(x, y, x, y - 1);
                relax(x, y, x + 1, y - 1);
            }
            for (int x = w - 1; x >= 0; --x)
                relax(x, y, x + 1, y);
        }
        for (int y = h - 1; y >= 0; --y) {
            for (int x = w - 1; x >= 0; --x) {
                relax(x, y, x + 1, y);
                relax(x, y, x + 1, y + 1);
                relax(x, y, x, y + 1);
                relax(x, y, x - 1, y + 1);
            }
            for (int x = 0; x < w; ++x)
                relax(x, y, x - 1, y);
        }
    }

    for (double& d : distance)
        d = std::min(d, cap);
    return distance;
}

} // namespace


TileSpec uniformTile(unsigned mask, double seam) {
    TileSpec spec;
    spec.mask = mask;
    for (double& c : spec.crossings)
        c = seam;
    return spec;
}


std::vector<std::string> validateParams(GradientParams& params) {
    std::vector<std::string> warnings;
    if (params.width < 2 || params.height < 2)
        throw std::invalid_argument("Tiles must be at least 2x2 pixels");
    if (!(params.seam > 0.0 && params.seam < 1.0))
        throw std::invalid_argument("seam must be between 0 and 1 (exclusive)");
    if (!(params.spread >= 0.0) || !(params.seam - params.spread > 0.0 && params.seam + params.spread < 1.0))
        throw std::invalid_argument("seam crossings must stay between 0 and 1 (exclusive)");
    if (!(params.blend >= 0.0))
        throw std::invalid_argument("blend must not be negative");
    if (!(params.roughness >= 0.0))
        throw std::invalid_argument("roughness must not be negative");
    if (params.samples != 0 && params.samples < 3)
        throw std::invalid_argument("samples must be 0 (automatic) or at least 3");
    if (params.waves < 1)
        throw std::invalid_argument("waves must be at least 1");
    if (!(params.scale >= 0.0))
        throw std::invalid_argument("scale must not be negative");
    if (params.octaves < 1 || params.octaves > 16)
        throw std::invalid_argument("octaves must be between 1 and 16");
    if (!(params.reach >= 0.0) || !(params.cliff >= 0.0))
        throw std::invalid_argument("decoration widths and cliff heights must not be negative");

    // Each corner pixel must be pure texture, otherwise the four tiles meeting at a corner can
    // disagree. That needs the blend to fit between the seam crossing and the tile corners.
    double pixel = 1.0 / std::min(params.width, params.height);
    double nearest = std::min(params.seam, 1.0 - params.seam) - params.spread;
    double maxBlend = nearest - pixel;
    if (maxBlend <= 0.0)
        throw std::invalid_argument("seam is too close to the tile edge for this tile size");
    if (params.blend > maxBlend) {
        std::ostringstream message;
        message.precision(3);
        message << "blend " << params.blend << " is too wide for seam " << params.seam << " (the blend must fit "
                << "between the seam and the tile corners); using " << maxBlend;
        warnings.push_back(message.str());
        params.blend = maxBlend;
    }
    if (params.reach > maxBlend) {
        std::ostringstream message;
        message.precision(3);
        message << "decorations reaching " << params.reach << " from the seam do not fit between the seam and the "
                << "tile corners; reaching " << maxBlend << " instead";
        warnings.push_back(message.str());
        params.reach = maxBlend;
    }
    // A cliff needs room for the wall below the seam and for straight crossings
    if (params.cliff > 0.0 && edgeMargin(params) + params.cliff + pixel > nearest) {
        std::ostringstream message;
        message.precision(3);
        message << "a cliff of " << params.cliff << " does not fit: the seam crossings need room for the blend "
                << "and the wall twice over; lower the cliff or the blend, or move the seam towards 0.5";
        throw std::invalid_argument(message.str());
    }
    return warnings;
}


void addPatches(Gradient& g, const GradientParams& params, int count, double size, bool bottom, std::mt19937_64& rng) {
    if (count <= 0 || size <= 0.0)
        return;
    const double margin = edgeMargin(params);
    const double radius = size / 2.0;
    // Room for the largest radius with its wobble, plus the blend, inside the margins
    const double room = 1.0 - 2.0 * (margin + 1.3 * radius);
    if (room < 0.0)
        throw std::invalid_argument("patches of size " + std::to_string(size) + " do not fit inside the tiles; make "
                                    "them smaller or lower the blend");
    const int w = g.width, h = g.height;
    const double cap = std::max(params.blend, params.reach);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    for (int k = 0; k < count; ++k) {
        const Vec2 centre{margin + 1.3 * radius + room * unit(rng), margin + 1.3 * radius + room * unit(rng)};
        const double r = radius * (0.6 + 0.4 * unit(rng));
        // The outline wobbles by up to 30% with a few random harmonics
        double amp[3], phase[3];
        for (int i = 0; i < 3; ++i) {
            amp[i] = 0.1 * unit(rng);
            phase[i] = 2.0 * PI * unit(rng);
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const double dx = (x + 0.5) / w - centre.x, dy = (y + 0.5) / h - centre.y;
                const double angle = std::atan2(dy, dx);
                double edge = r;
                for (int i = 0; i < 3; ++i)
                    edge += r * amp[i] * std::sin((i + 2) * angle + phase[i]);
                // Approximately the distance to the outline: positive inside the patch
                const double inside = edge - std::sqrt(dx * dx + dy * dy);
                const size_t index = (size_t)y * w + x;
                const double weight = params.blend > 0.0 ? std::clamp(0.5 + 0.5 * inside / params.blend, 0.0, 1.0)
                                                         : (inside > 0.0 ? 1.0 : 0.0);
                float& value = g.weights[index];
                value = bottom ? std::max(value, (float)weight) : std::min(value, (float)(1.0 - weight));
                if (!g.distance.empty()) {
                    const float d = (float)std::clamp(inside, -cap, cap);
                    g.distance[index] = bottom ? std::max(g.distance[index], d) : std::min(g.distance[index], -d);
                }
            }
        }
    }
}


Gradient generateGradient(unsigned mask, const GradientParams& params, std::mt19937_64& rng) {
    return generateGradient(uniformTile(mask, params.seam), params, rng);
}


Gradient generateGradient(const TileSpec& spec, const GradientParams& params, std::mt19937_64& rng,
                          const SeamGuide* guide) {
    const int w = params.width, h = params.height;
    Gradient g;
    g.width = w;
    g.height = h;

    const double straight = params.cliff > 0.0 ? edgeMargin(params) + params.cliff : 0.0;
    TileShape shape = tileShape(spec, params, straight);
    const double cap = std::max(params.blend, params.reach);
    if (shape.curves.empty()) {
        g.weights.assign((size_t)w * h, shape.outside == Material::Top ? 0.0f : 1.0f);
        if (params.signedDistance)
            g.distance.assign((size_t)w * h, (float)(shape.outside == Material::Top ? -cap : cap));
        return g;
    }
    for (Curve& c : shape.curves)
        perturbCurve(c, params, rng, guide);

    // Distance to the nearest seam, capped at the blend distance
    std::vector<Segment> segments;
    for (const Curve& c : shape.curves) {
        int first = (int)segments.size(), last = first + (int)c.points.size() - 2;
        for (size_t i = 1; i < c.points.size(); ++i)
            segments.push_back({c.points[i - 1], c.points[i], first, last});
    }
    // With no blend distance, every pixel is purely the texture on its side of the seam
    const double blend = params.blend;
    const double reach = params.signedDistance ? cap : blend;
    std::vector<double> distance;
    if (reach > 0.0)
        distance = params.referenceDistance ? distanceFieldReference(segments, w, h, reach)
                                            : distanceField(segments, w, h, reach);

    g.weights.resize((size_t)w * h);
    if (params.signedDistance)
        g.distance.resize((size_t)w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = (size_t)y * w + x;
            Vec2 p{(x + 0.5) / w, (y + 0.5) / h};
            Material m = shape.outside;
            for (const Curve& c : shape.curves) {
                if (c.contains(p)) {
                    m = c.inside;
                    break;
                }
            }
            double d = reach > 0.0 ? distance[i] : 0.0;
            double half = blend > 0.0 ? 0.5 * std::min(d, blend) / blend : 0.5;
            double weight = m == Material::Bottom ? 0.5 + half : 0.5 - half;
            g.weights[i] = (float)std::clamp(weight, 0.0, 1.0);
            if (params.signedDistance)
                g.distance[i] = (float)(m == Material::Bottom ? d : -d);
        }
    }
    return g;
}


std::mt19937_64 tileRng(uint64_t seed, unsigned mask) {
    std::seed_seq seq{(uint32_t)seed, (uint32_t)(seed >> 32), (uint32_t)mask};
    return std::mt19937_64(seq);
}

} // namespace ct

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
 * A seam inside one tile: a line from one edge to the opposite edge, or a quarter arc around a
 * corner. The canonical (noise-free) shape is perturbed by per-sample offsets, perpendicular to
 * the line or radial for the arc.
 */
struct Curve {
    bool isArc = false;
    bool horizontal = false; ///< line: runs from the left edge to the right edge, offsets along y
    bool insideLow = false;  ///< line: the inside region has a smaller coordinate than the line
    Vec2 corner;             ///< arc: the corner it curves around
    double base = 0.0;       ///< line: canonical coordinate; arc: canonical radius
    Material inside = Material::Top;
    std::vector<double> offsets;
    std::vector<Vec2> points;
    double minOffset = 0.0, maxOffset = 0.0; ///< range of offsets, set by perturbCurve

    double length() const { return isArc ? HALF_PI * base : 1.0; }

    /** Offset at curve parameter t in [0, 1] */
    double offsetAt(double t) const {
        double f = std::clamp(t, 0.0, 1.0) * (offsets.size() - 1);
        size_t i = std::min((size_t)f, offsets.size() - 2);
        double frac = f - (double)i;
        return offsets[i] * (1.0 - frac) + offsets[i + 1] * frac;
    }

    /** Position for parameter t at a given radius (arc) or coordinate (line) */
    Vec2 pointAt(double t, double value) const {
        if (isArc) {
            double angle = t * HALF_PI;
            double dx = corner.x == 0.0 ? 1.0 : -1.0;
            double dy = corner.y == 0.0 ? 1.0 : -1.0;
            return {corner.x + dx * value * std::cos(angle), corner.y + dy * value * std::sin(angle)};
        }
        return horizontal ? Vec2{t, value} : Vec2{value, t};
    }

    bool contains(Vec2 p) const {
        if (isArc) {
            double a = std::abs(p.x - corner.x);
            double b = std::abs(p.y - corner.y);
            double r2 = a * a + b * b;
            double low = std::max(0.0, base + minOffset), high = base + maxOffset;
            if (r2 < low * low)
                return true;
            if (r2 >= high * high)
                return false;
            double t = std::atan2(b, a) / HALF_PI;
            return std::sqrt(r2) < base + offsetAt(t);
        }
        double along = horizontal ? p.x : p.y;
        double across = horizontal ? p.y : p.x;
        double seam = base + offsetAt(along);
        return insideLow ? across < seam : across > seam;
    }
};


Curve makeLine(bool horizontal, double base, bool insideLow) {
    Curve c;
    c.horizontal = horizontal;
    c.base = base;
    c.insideLow = insideLow;
    c.inside = Material::Top;
    return c;
}


Curve makeArc(unsigned cornerBit, double radius, Material inside) {
    Curve c;
    c.isArc = true;
    c.corner = {(cornerBit == CORNER_TR || cornerBit == CORNER_BR) ? 1.0 : 0.0,
                (cornerBit == CORNER_BL || cornerBit == CORNER_BR) ? 1.0 : 0.0};
    c.base = radius;
    c.inside = inside;
    return c;
}


/**
 * The canonical seams of a tile and the material outside all of them
 */
struct TileShape {
    Material outside = Material::Bottom;
    std::vector<Curve> curves;
};


TileShape tileShape(unsigned mask, const GradientParams& params) {
    const double s = params.seam;
    const unsigned corners[4] = {CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR};
    int topCount = 0;
    for (unsigned c : corners)
        topCount += (mask & c) ? 1 : 0;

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
        shape.curves.push_back(makeArc(mask, s, Material::Top));
        break;
    case 3:
        // A quarter disc of bottom texture around the one bottom corner
        shape.outside = Material::Top;
        shape.curves.push_back(makeArc(~mask & 15u, 1.0 - s, Material::Bottom));
        break;
    default:
        shape.outside = Material::Bottom;
        if (mask == (CORNER_TL | CORNER_TR))
            shape.curves.push_back(makeLine(true, s, true));
        else if (mask == (CORNER_BL | CORNER_BR))
            shape.curves.push_back(makeLine(true, 1.0 - s, false));
        else if (mask == (CORNER_TL | CORNER_BL))
            shape.curves.push_back(makeLine(false, s, true));
        else if (mask == (CORNER_TR | CORNER_BR))
            shape.curves.push_back(makeLine(false, 1.0 - s, false));
        else {
            // Diagonal: two opposite corners of each texture
            Material keep = params.diagonals == DiagonalConnect::Top ? Material::Top : Material::Bottom;
            shape.outside = keep;
            for (unsigned c : corners) {
                bool isTop = (mask & c) != 0;
                if (keep == Material::Top && !isTop)
                    shape.curves.push_back(makeArc(c, 1.0 - s, Material::Bottom));
                else if (keep == Material::Bottom && isTop)
                    shape.curves.push_back(makeArc(c, s, Material::Top));
            }
        }
        break;
    }
    return shape;
}


/**
 * Adds noise to a canonical curve and builds its polyline.
 *
 * Two rules keep tiles seamless:
 * - Near the edges the curve crosses, the noise is exactly zero, so every tile sees the same
 *   straight crossing there (the band is wider than the blend distance).
 * - Elsewhere the curve stays at least the blend distance away from every tile edge, so the
 *   noisy part never influences pixels on the tile border.
 */
void perturbCurve(Curve& curve, const GradientParams& params, std::mt19937_64& rng) {
    const double pixel = 1.0 / std::min(params.width, params.height);
    const double margin = params.blend + pixel;
    const double ramp = std::max(margin, 0.15);
    const int perTile = params.samples > 0 ? params.samples - 1 : std::max(params.width, params.height);
    const int n = std::max(3, (int)std::lround(perTile * curve.length()) + 1);

    curve.offsets = seamNoise(n, params.roughness * std::sqrt(curve.length()), curve.length(), params, rng);

    // Fade the noise out near the crossed edges
    for (int i = 0; i < n; ++i) {
        double t = (double)i / (n - 1);
        double edgeDistance = curve.isArc
            ? curve.base * std::min(std::sin(t * HALF_PI), std::cos(t * HALF_PI))
            : std::min(t, 1.0 - t);
        curve.offsets[i] *= smoothstep(margin, margin + ramp, edgeDistance);
    }

    // Scale the noise down if it would bring the curve within `margin` of any tile edge
    double scale = 1.0;
    for (int i = 0; i < n; ++i) {
        double offset = curve.offsets[i];
        if (offset == 0.0)
            continue;
        double low, high; // allowed range of the radius (arc) or coordinate (line)
        if (curve.isArc) {
            double angle = (double)i / (n - 1) * HALF_PI;
            double c = std::cos(angle), s = std::sin(angle);
            low = margin / std::min(c, s);
            high = (1.0 - margin) / std::max(c, s);
        } else {
            low = margin;
            high = 1.0 - margin;
        }
        double limit = offset > 0.0 ? (high - curve.base) / offset : (low - curve.base) / offset;
        scale = std::min(scale, std::max(0.0, limit));
    }

    curve.points.resize(n);
    curve.minOffset = curve.maxOffset = 0.0;
    for (int i = 0; i < n; ++i) {
        curve.offsets[i] *= scale;
        curve.minOffset = std::min(curve.minOffset, curve.offsets[i]);
        curve.maxOffset = std::max(curve.maxOffset, curve.offsets[i]);
        double t = (double)i / (n - 1);
        curve.points[i] = curve.pointAt(t, curve.base + curve.offsets[i]);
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


std::vector<std::string> validateParams(GradientParams& params) {
    std::vector<std::string> warnings;
    if (params.width < 2 || params.height < 2)
        throw std::invalid_argument("Tiles must be at least 2x2 pixels");
    if (!(params.seam > 0.0 && params.seam < 1.0))
        throw std::invalid_argument("seam must be between 0 and 1 (exclusive)");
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

    // Each corner pixel must be pure texture, otherwise the four tiles meeting at a corner can
    // disagree. That needs the blend to fit between the seam crossing and the tile corners.
    double pixel = 1.0 / std::min(params.width, params.height);
    double maxBlend = std::min(params.seam, 1.0 - params.seam) - pixel;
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
    return warnings;
}


Gradient generateGradient(unsigned mask, const GradientParams& params, std::mt19937_64& rng) {
    const int w = params.width, h = params.height;
    Gradient g;
    g.width = w;
    g.height = h;

    TileShape shape = tileShape(mask & 15u, params);
    if (shape.curves.empty()) {
        g.weights.assign((size_t)w * h, shape.outside == Material::Top ? 0.0f : 1.0f);
        return g;
    }
    for (Curve& c : shape.curves)
        perturbCurve(c, params, rng);

    // Distance to the nearest seam, capped at the blend distance
    std::vector<Segment> segments;
    for (const Curve& c : shape.curves) {
        int first = (int)segments.size(), last = first + (int)c.points.size() - 2;
        for (size_t i = 1; i < c.points.size(); ++i)
            segments.push_back({c.points[i - 1], c.points[i], first, last});
    }
    // With no blend distance, every pixel is purely the texture on its side of the seam
    const double blend = params.blend;
    std::vector<double> distance;
    if (blend > 0.0)
        distance = params.referenceDistance ? distanceFieldReference(segments, w, h, blend)
                                            : distanceField(segments, w, h, blend);

    g.weights.resize((size_t)w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            Vec2 p{(x + 0.5) / w, (y + 0.5) / h};
            Material m = shape.outside;
            for (const Curve& c : shape.curves) {
                if (c.contains(p)) {
                    m = c.inside;
                    break;
                }
            }
            double half = blend > 0.0 ? 0.5 * distance[(size_t)y * w + x] / blend : 0.5;
            double weight = m == Material::Bottom ? 0.5 + half : 0.5 - half;
            g.weights[(size_t)y * w + x] = (float)std::clamp(weight, 0.0, 1.0);
        }
    }
    return g;
}


std::mt19937_64 tileRng(uint64_t seed, unsigned mask) {
    std::seed_seq seq{(uint32_t)seed, (uint32_t)(seed >> 32), (uint32_t)mask};
    return std::mt19937_64(seq);
}

} // namespace ct

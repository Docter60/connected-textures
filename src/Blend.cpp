/**
 * @file Blend.cpp
 *
 * Blend implementation file
 */
#include "Blend.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace ct {

namespace {

double srgbToLinear(double v) {
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}


/**
 * Converts stored sample values to floats in [0, 1] and back, for one bit depth and colour space.
 * Decoding is a table lookup. Encoding to sRGB finds the stored value whose range contains v by
 * binary search over the range boundaries, which gives the same result as rounding the exact
 * sRGB curve without evaluating pow per sample.
 */
struct SampleCodec {
    int maxValue = 255;
    bool linear = false;
    std::vector<float> toFloat;    ///< by stored value
    std::vector<float> boundaries; ///< linear: value k encodes everything in [boundaries[k-1], boundaries[k])
    /** linear: the smallest stored value in each of BUCKETS equal slices of [0, 1] */
    std::vector<unsigned> bucketStart;
    static constexpr int BUCKETS = 1 << 16;

    SampleCodec(int depth, bool linear) : maxValue(depth == 16 ? 65535 : 255), linear(linear) {
        toFloat.resize((size_t)maxValue + 1);
        for (int i = 0; i <= maxValue; ++i)
            toFloat[i] = (float)(linear ? srgbToLinear((double)i / maxValue) : (double)i / maxValue);
        if (linear) {
            boundaries.resize((size_t)maxValue);
            for (int k = 0; k < maxValue; ++k)
                boundaries[k] = (float)srgbToLinear((k + 0.5) / maxValue);
            bucketStart.resize(BUCKETS);
            unsigned k = 0;
            for (int b = 0; b < BUCKETS; ++b) {
                float start = (float)b / BUCKETS;
                while (k < (unsigned)maxValue && boundaries[k] <= start)
                    ++k;
                bucketStart[b] = k;
            }
        }
    }

    unsigned encode(float v) const {
        v = std::clamp(v, 0.0f, 1.0f);
        if (!linear)
            return (unsigned)std::lround(v * (float)maxValue);
        // Start at the bucket's first value and step past the few boundaries inside the bucket
        unsigned k = bucketStart[std::min(BUCKETS - 1, (int)(v * BUCKETS))];
        while (k < (unsigned)maxValue && boundaries[k] <= v)
            ++k;
        return k;
    }

    static const SampleCodec& get(int depth, bool linear) {
        static const SampleCodec codecs[4] = {{8, false}, {8, true}, {16, false}, {16, true}};
        return codecs[(depth == 16 ? 2 : 0) + (linear ? 1 : 0)];
    }
};

} // namespace


Image blendTile(const Image& top, const Image& bottom, const Gradient& gradient, ColorSpace space) {
    if (top.width != bottom.width || top.height != bottom.height || top.channels != bottom.channels ||
        top.depth != bottom.depth)
        throw std::invalid_argument("blendTile: textures must have the same size, channel count and depth");
    if (gradient.width != top.width || gradient.height != top.height)
        throw std::invalid_argument("blendTile: gradient size does not match the textures");

    const int channels = top.channels;
    const bool hasAlpha = channels == 2 || channels == 4;
    const int colorChannels = hasAlpha ? channels - 1 : channels;
    const SampleCodec& color = SampleCodec::get(top.depth, space == ColorSpace::Linear);
    const SampleCodec& plain = SampleCodec::get(top.depth, false);
    const size_t pixelBytes = top.bytesPerPixel();

    Image out(top.width, top.height, channels, top.depth);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const float r = gradient.at(x, y);
            if (r <= 0.0f || r >= 1.0f) {
                const unsigned char* src = r <= 0.0f ? top.at(x, y) : bottom.at(x, y);
                std::memcpy(out.at(x, y), src, pixelBytes);
                continue;
            }

            float ta = hasAlpha ? plain.toFloat[top.sample(x, y, channels - 1)] : 1.0f;
            float ba = hasAlpha ? plain.toFloat[bottom.sample(x, y, channels - 1)] : 1.0f;
            float alpha = (1.0f - r) * ta + r * ba;
            for (int c = 0; c < colorChannels; ++c) {
                float tc = color.toFloat[top.sample(x, y, c)], bc = color.toFloat[bottom.sample(x, y, c)];
                float mixed = alpha > 0.0f ? ((1.0f - r) * ta * tc + r * ba * bc) / alpha : (1.0f - r) * tc + r * bc;
                out.setSample(x, y, c, color.encode(mixed));
            }
            if (hasAlpha)
                out.setSample(x, y, channels - 1, plain.encode(alpha));
        }
    }
    return out;
}


Image blendImages(const Image& top, const Image& bottom, const Gradient& gradient, MapKind kind, ColorSpace space) {
    if (kind == MapKind::Color)
        return blendTile(top, bottom, gradient, space);
    if (top.width != bottom.width || top.height != bottom.height || top.channels != bottom.channels ||
        top.depth != bottom.depth)
        throw std::invalid_argument("blendImages: maps must have the same size, channel count and depth");
    if (gradient.width != top.width || gradient.height != top.height)
        throw std::invalid_argument("blendImages: gradient size does not match the maps");

    const int channels = top.channels;
    const bool normal = kind == MapKind::Normal && channels >= 3;
    const SampleCodec& plain = SampleCodec::get(top.depth, false);
    const size_t pixelBytes = top.bytesPerPixel();

    Image out(top.width, top.height, channels, top.depth);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const float r = gradient.at(x, y);
            if (r <= 0.0f || r >= 1.0f) {
                std::memcpy(out.at(x, y), (r <= 0.0f ? top : bottom).at(x, y), pixelBytes);
                continue;
            }
            int c = 0;
            if (normal) {
                float n[3], length = 0.0f;
                for (int i = 0; i < 3; ++i) {
                    float a = plain.toFloat[top.sample(x, y, i)] * 2.0f - 1.0f;
                    float b = plain.toFloat[bottom.sample(x, y, i)] * 2.0f - 1.0f;
                    n[i] = (1.0f - r) * a + r * b;
                    length += n[i] * n[i];
                }
                length = std::sqrt(length);
                for (int i = 0; i < 3; ++i) {
                    float v = length > 0.0f ? n[i] / length : (i == 2 ? 1.0f : 0.0f);
                    out.setSample(x, y, i, plain.encode(v * 0.5f + 0.5f));
                }
                c = 3;
            }
            for (; c < channels; ++c) {
                float a = plain.toFloat[top.sample(x, y, c)], b = plain.toFloat[bottom.sample(x, y, c)];
                out.setSample(x, y, c, plain.encode((1.0f - r) * a + r * b));
            }
        }
    }
    return out;
}


Image blendStack(const std::vector<const Image*>& textures, const std::vector<const Gradient*>& weights, MapKind kind,
                 ColorSpace space) {
    const size_t n = textures.size();
    if (n < 2 || weights.size() != n - 1)
        throw std::invalid_argument("blendStack: needs two or more textures and a gradient between each");
    if (n == 2)
        return kind == MapKind::Color ? blendTile(*textures[1], *textures[0], *weights[0], space)
                                      : blendImages(*textures[1], *textures[0], *weights[0], kind, space);
    const Image& first = *textures[0];
    for (size_t t = 0; t < n; ++t) {
        const Image& image = *textures[t];
        if (image.width != first.width || image.height != first.height || image.channels != first.channels ||
            image.depth != first.depth)
            throw std::invalid_argument("blendStack: textures must have the same size, channel count and depth");
        if (t > 0 && (weights[t - 1]->width != first.width || weights[t - 1]->height != first.height))
            throw std::invalid_argument("blendStack: gradient size does not match the textures");
    }

    const int channels = first.channels;
    const bool hasAlpha = channels == 2 || channels == 4;
    const int colorChannels = hasAlpha ? channels - 1 : channels;
    const bool color = kind == MapKind::Color;
    const bool normal = kind == MapKind::Normal && channels >= 3;
    const SampleCodec& colorCodec = SampleCodec::get(first.depth, color && space == ColorSpace::Linear);
    const SampleCodec& plain = SampleCodec::get(first.depth, false);
    const size_t pixelBytes = first.bytesPerPixel();

    Image out(first.width, first.height, channels, first.depth);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            // Start from the highest terrain that covers the pixel completely
            size_t start = 0;
            for (size_t t = n - 1; t >= 1; --t) {
                if (weights[t - 1]->at(x, y) <= 0.0f) {
                    start = t;
                    break;
                }
            }
            bool pure = true;
            for (size_t t = start + 1; t < n; ++t)
                pure = pure && weights[t - 1]->at(x, y) >= 1.0f;
            if (pure) {
                std::memcpy(out.at(x, y), textures[start]->at(x, y), pixelBytes);
                continue;
            }

            // Mix upwards; colours premultiplied by alpha, with a plain mix kept for full transparency
            float alpha = 1.0f, premultiplied[4] = {}, mixed[4] = {};
            auto sampleOf = [&](size_t t, int c) {
                const SampleCodec& codec = color && c < colorChannels ? colorCodec : plain;
                return codec.toFloat[textures[t]->sample(x, y, c)];
            };
            for (size_t t = start; t < n; ++t) {
                const float r = t == start ? 0.0f : weights[t - 1]->at(x, y);
                const float a = color && hasAlpha ? sampleOf(t, channels - 1) : 1.0f;
                for (int c = 0; c < channels; ++c) {
                    float v = sampleOf(t, c);
                    if (normal && c < 3)
                        v = v * 2.0f - 1.0f;
                    mixed[c] = (1.0f - r) * v + r * mixed[c];
                    if (color && c < colorChannels)
                        premultiplied[c] = (1.0f - r) * a * v + r * premultiplied[c];
                }
                alpha = (1.0f - r) * a + r * alpha;
            }
            int c = 0;
            if (normal) {
                float length = std::sqrt(mixed[0] * mixed[0] + mixed[1] * mixed[1] + mixed[2] * mixed[2]);
                for (; c < 3; ++c) {
                    float v = length > 0.0f ? mixed[c] / length : (c == 2 ? 1.0f : 0.0f);
                    out.setSample(x, y, c, plain.encode(v * 0.5f + 0.5f));
                }
            }
            for (; c < channels; ++c) {
                if (color && c < colorChannels)
                    out.setSample(x, y, c, colorCodec.encode(alpha > 0.0f ? premultiplied[c] / alpha : mixed[c]));
                else if (color && hasAlpha)
                    out.setSample(x, y, c, plain.encode(alpha));
                else
                    out.setSample(x, y, c, plain.encode(mixed[c]));
            }
        }
    }
    return out;
}


HeightMap heightMap(const Image& image) {
    HeightMap map;
    map.width = image.width;
    map.height = image.height;
    map.values.resize((size_t)image.width * image.height);
    const int color = image.channels == 2 || image.channels == 4 ? image.channels - 1 : image.channels;
    const float scale = 1.0f / (float)image.maxValue();
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            float v = color >= 3 ? 0.299f * image.sample(x, y, 0) + 0.587f * image.sample(x, y, 1) +
                                       0.114f * image.sample(x, y, 2)
                                 : (float)image.sample(x, y, 0);
            map.values[(size_t)y * image.width + x] = v * scale;
        }
    }
    return map;
}


namespace {

/** 8x8 Bayer matrix: thresholds for ordered dithering */
constexpr unsigned char BAYER8[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
    {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37},  {63, 31, 55, 23, 61, 29, 53, 21},
};


/** A threshold in (0, 1) that looks random but depends only on the pixel position */
float noiseThreshold(int x, int y) {
    uint64_t v = (uint64_t)(uint32_t)x * 0x9E3779B97F4A7C15ull ^ ((uint64_t)(uint32_t)y + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full;
    v ^= v >> 31;
    v *= 0xBF58476D1CE4E5B9ull;
    v ^= v >> 29;
    return ((float)(v >> 40) + 0.5f) / 16777216.0f;
}

} // namespace


void shapeWeights(Gradient& weights, const HeightMap* top, const HeightMap* bottom, const WeightOptions& options) {
    const bool heights = options.height > 0.0;
    if (heights) {
        for (const HeightMap* map : {top, bottom}) {
            if (!map || map->width != weights.width || map->height != weights.height)
                throw std::invalid_argument("shapeWeights: height maps must match the tile size");
        }
    }
    if (!heights && options.dither == Dither::None)
        return;

    const float k = (float)options.height;
    const float sharpness = 1.0f + 4.0f * k;
    for (int y = 0; y < weights.height; ++y) {
        for (int x = 0; x < weights.width; ++x) {
            float& r = weights.weights[(size_t)y * weights.width + x];
            if (r <= 0.0f || r >= 1.0f)
                continue;
            if (heights) {
                // Shift the transition towards the higher texture, most strongly mid-way, and
                // sharpen it. At r = 0 and r = 1 nothing changes.
                float shift = k * (bottom->at(x, y) - top->at(x, y)) * 4.0f * r * (1.0f - r);
                r = std::clamp(0.5f + sharpness * (r - 0.5f + shift), 0.0f, 1.0f);
            }
            if (options.dither != Dither::None && r > 0.0f && r < 1.0f) {
                float threshold = options.dither == Dither::Ordered ? (BAYER8[y % 8][x % 8] + 0.5f) / 64.0f
                                                                     : noiseThreshold(x, y);
                r = r > threshold ? 1.0f : 0.0f;
            }
        }
    }
}


Image weightImage(const Gradient& weights) {
    Image image(weights.width, weights.height, 1, 16);
    for (int y = 0; y < weights.height; ++y)
        for (int x = 0; x < weights.width; ++x)
            image.setSample(x, y, 0, (unsigned)std::lround((1.0f - weights.at(x, y)) * 65535.0f));
    return image;
}


Image weightImage(const std::vector<const Gradient*>& weights) {
    if (weights.empty() || weights.size() > 4)
        throw std::invalid_argument("weight images hold one to four seams");
    if (weights.size() == 1)
        return weightImage(*weights[0]);
    const Gradient& first = *weights[0];
    Image image(first.width, first.height, weights.size() == 2 ? 3 : (int)weights.size(), 16);
    for (size_t t = 0; t < weights.size(); ++t)
        for (int y = 0; y < first.height; ++y)
            for (int x = 0; x < first.width; ++x)
                image.setSample(x, y, (int)t, (unsigned)std::lround((1.0f - weights[t]->at(x, y)) * 65535.0f));
    return image;
}

} // namespace ct

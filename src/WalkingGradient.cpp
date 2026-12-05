/**
 * @file WalkingGradient.cpp
 * 
 * WalkingGradient implementation file
 */
#include "WalkingGradient.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

#include "stb_image_write.h"

namespace glm {
    /** Minimal 2D vector; replaces the three glm features this file used. */
    struct vec2 {
        float x = 0.0f, y = 0.0f;
        vec2() = default;
        vec2(float x_, float y_) : x(x_), y(y_) {}
        vec2 operator+(const vec2& o) const { return {x + o.x, y + o.y}; }
        vec2 operator-(const vec2& o) const { return {x - o.x, y - o.y}; }
        vec2 operator*(float s) const { return {x * s, y * s}; }
    };

    static float dot(const vec2& a, const vec2& b) { return a.x * b.x + a.y * b.y; }

    static float distance(const vec2& a, const vec2& b) {
        vec2 d = a - b;
        return std::sqrt(dot(d, d));
    }

    /** Closest point to p on the segment a-b. */
    static vec2 closestPointOnLine(const vec2& p, const vec2& a, const vec2& b) {
        vec2 ab = b - a;
        float len2 = dot(ab, ab);
        if (len2 <= 0.0f)
            return a;
        float t = std::clamp(dot(p - a, ab) / len2, 0.0f, 1.0f);
        return a + ab * t;
    }
}

static constexpr double PI = 3.14159265358979323846;
static constexpr double HALF_PI = PI / 2.0;
static constexpr double QUARTER_PI = PI / 4.0;


/**
 * Number of samples used for a corner (quarter circle) seam
 */
static int cornerSampleCount(const WGSettings& wgs) {
    return std::max(2, (int)(QUARTER_PI * wgs.sampleCount)); // Quarter circle ratio
}


/**
 * Converts a euclidean/cartesian coordinate to a polar coordinate
 * 
 * @param u a euclidean/cartesian coordinate
 * @return polar coordinate
 */
static glm::vec2 polar(const glm::vec2& u) {
    return {std::sqrt(u.x * u.x + u.y * u.y), std::atan2(u.y, u.x)};
}


/**
 * Converts a polar coordinate to a euclidean/cartesian coordinate
 * 
 * @param u a polar coordinate
 * @return euclidean/cartesian coordinate
 */
static glm::vec2 euclidean(const glm::vec2& u) {
    return {u.x * std::cos(u.y), u.x * std::sin(u.y)};
}

static std::vector<glm::vec2> generateEdgeSamples(const WGSettings& wgs) {
    std::vector<glm::vec2> samples(wgs.sampleCount);

    unsigned seed;
    std::default_random_engine generator;
    std::normal_distribution<float> distribution(0.0f, 0.5f);

    float width_ratio = wgs.width / (float)(wgs.sampleCount - 1);
    do {
        seed = std::chrono::system_clock::now().time_since_epoch().count();
        generator.seed(seed);
        samples[0] = {0.0f, wgs.seamHeight};
        for(int i = 1; i < wgs.sampleCount; ++i) {
            float movement = distribution(generator) * wgs.variance;
            samples[i] = {i * width_ratio, samples[i - 1].y + movement};
        }
    } while (std::abs(samples[0].y - samples[wgs.sampleCount - 1].y) > 1.0f);

    return samples;
}

static std::vector<glm::vec2> generateCornerSamples(const WGSettings& wgs) {
    int sampleCount = cornerSampleCount(wgs);
    std::vector<glm::vec2> samples(sampleCount);

    unsigned seed;
    std::default_random_engine generator;
    std::normal_distribution<float> distribution(0.0f, 0.5f);

    float width_ratio = (float)(HALF_PI / (sampleCount - 1.0));
    do {
        seed = std::chrono::system_clock::now().time_since_epoch().count();
        generator.seed(seed);
        samples[0] = {wgs.seamHeight, 0.0f};
        for(int i = 1; i < sampleCount; ++i) {
            float movement = distribution(generator) * wgs.variance;
            samples[i] = {samples[i - 1].x + movement, i * width_ratio};
        }
    } while (std::abs(samples[0].x - samples[sampleCount - 1].x) > 1.0f);

    return samples;
}

static float generateEdgeGradientPixel(const std::vector<glm::vec2>& samples, int x, int y, const WGSettings& wgs) {
    float dw = std::numeric_limits<float>::max();
    glm::vec2 v((float)x, (float)y), currentPoint, closestPoint;
    for(int i = 1; i < (int)samples.size(); ++i) {
        currentPoint = glm::closestPointOnLine(v, samples[i], samples[i - 1]);
        float d = glm::distance(v, currentPoint);
        if(d < dw) {
            dw = d;
            closestPoint = currentPoint;
        }
    }
    if(closestPoint.y < y)
        return std::min(1.0f, 0.5f + dw / (2.0f * wgs.steepness));
    else
        return 0.5f - std::min(0.5f, dw / (2.0f * wgs.steepness));
}

static float generateCornerGradientPixel(const std::vector<glm::vec2>& samples, int x, int y, const WGSettings& wgs) {
    float dw = std::numeric_limits<float>::max();
    glm::vec2 v((float)x, (float)y), currentPoint, closestPoint;
    for(int i = 1; i < (int)samples.size(); ++i) {
        currentPoint = glm::closestPointOnLine(v, samples[i - 1], samples[i]);
        float d = glm::distance(v, currentPoint);
        if(d < dw) {
            dw = d;
            closestPoint = currentPoint;
        }
    }
    glm::vec2 polarClosestPoint = polar(closestPoint);
    glm::vec2 polarPixelPoint = polar(v);
    if(polarClosestPoint.x < polarPixelPoint.x)
        return std::min(1.0f, 0.5f + dw / (2.0f * wgs.steepness));
    else
        return 0.5f - std::min(0.5f, dw / (2.0f * wgs.steepness));
}

static void generateEdgeGradient(std::vector<float>& data, const WGSettings& wgs) {
    std::vector<glm::vec2> samples = generateEdgeSamples(wgs);

    for(int y = 0; y < wgs.height; ++y) {
        int yOffset = y * wgs.width;
        for(int x = 0; x < wgs.width; ++x) {
            data[yOffset + x] = generateEdgeGradientPixel(samples, x, y, wgs);
        }
    }
}

static void generateCornerGradient(std::vector<float>& data, const WGSettings& wgs) {
    std::vector<glm::vec2> samples = generateCornerSamples(wgs);
    std::vector<glm::vec2> eSamples(samples.size());

    for(size_t i = 0; i < samples.size(); ++i) {
        eSamples[i] = euclidean(samples[i]);
    }

    for(int y = 0; y < wgs.height; ++y) {
        int yOffset = y * wgs.width;
        for(int x = 0; x < wgs.width; ++x) {
            data[yOffset + x] = generateCornerGradientPixel(eSamples, x, y, wgs);
        }
    }
}

static void generateGradient(std::vector<float>& data, const WGSettings& wgs) {
    if(wgs.isCorner)
        generateCornerGradient(data, wgs);
    else
        generateEdgeGradient(data, wgs);
}

WalkingGradient::WalkingGradient(const WGSettings& wgs) : data((size_t)wgs.width * wgs.height), width(wgs.width), height(wgs.height) {
    generateGradient(data, wgs);
}

float WalkingGradient::getValue(int x, int y) const {
    return data[(size_t)y * width + x];
}

void WalkingGradient::invert() {
    for(int i = 0; i < width * height; ++i) {
        data[i] = 1.0f - data[i];
    }
}

void WalkingGradient::flipX() {
    float temp;
    int yOffset;
    for(int y = 0; y < height; ++y) {
        yOffset = y * width;
        for(int x = 0; x < width / 2; ++x) {
            temp = data[yOffset + x];
            data[yOffset + x] = data[yOffset + (width - 1 - x)];
            data[yOffset + (width - 1 - x)] = temp;
        }
    }
}

void WalkingGradient::flipY() {
    float temp;
    int yOffset;
    for(int y = 0; y < height / 2; ++y) {
        yOffset = y * width;
        for(int x = 0; x < width; ++x) {
            temp = data[yOffset + x];
            data[yOffset + x] = data[(height - 1 - y) * width + x];
            data[(height - 1 - y) * width + x] = temp;
        }
    }
}

void WalkingGradient::transpose() {
    std::vector<float> transposed(data.size());
    for(int y = 0; y < height; ++y) {
        for(int x = 0; x < width; ++x) {
            transposed[(size_t)x * height + y] = data[(size_t)y * width + x];
        }
    }
    data.swap(transposed);
    std::swap(width, height);
}

void WalkingGradient::debug() const {
    std::vector<unsigned char> test(data.size());
    for(size_t i = 0; i < data.size(); ++i) {
        test[i] = (unsigned char)(255.0f * data[i] + 0.5f);
    }
    stbi_write_png("debug_walking_gradient.png", width, height, 1, test.data(), 0);
}
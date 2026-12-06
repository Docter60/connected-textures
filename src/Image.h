/**
 * @file Image.h
 *
 * Image container (8 or 16 bits per sample) plus image loading and PNG saving
 */
#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <vector>

namespace ct {

namespace fs = std::filesystem;


/**
 * An image with interleaved channels (1 = grey, 2 = grey + alpha, 3 = RGB, 4 = RGBA) and 8 or 16
 * bits per sample. 16-bit samples are stored as native-endian uint16_t.
 */
struct Image {
    int width = 0;
    int height = 0;
    int channels = 0;
    int depth = 8; ///< bits per sample: 8 or 16
    std::vector<unsigned char> pixels;

    Image() = default;
    Image(int width, int height, int channels, int depth = 8);

    bool empty() const { return pixels.empty(); }
    int bytesPerSample() const { return depth / 8; }
    size_t bytesPerPixel() const { return (size_t)channels * bytesPerSample(); }
    /** Largest sample value: 255 or 65535 */
    int maxValue() const { return depth == 16 ? 65535 : 255; }

    unsigned char* at(int x, int y) { return pixels.data() + index(x, y); }
    const unsigned char* at(int x, int y) const { return pixels.data() + index(x, y); }

    /** Sample c of pixel (x, y), in 0..maxValue() */
    unsigned sample(int x, int y, int c) const {
        const unsigned char* p = at(x, y) + (size_t)c * bytesPerSample();
        if (depth == 8)
            return *p;
        uint16_t v;
        std::memcpy(&v, p, 2);
        return v;
    }

    void setSample(int x, int y, int c, unsigned value) {
        unsigned char* p = at(x, y) + (size_t)c * bytesPerSample();
        if (depth == 8) {
            *p = (unsigned char)value;
        } else {
            uint16_t v = (uint16_t)value;
            std::memcpy(p, &v, 2);
        }
    }

    /**
     * Copies src into this image with its top-left corner at (x, y). Both images must have the
     * same channel count and depth.
     */
    void blit(const Image& src, int x, int y);

    /**
     * Copies the w x h region at (srcX, srcY) of src to (x, y) in this image
     */
    void blit(const Image& src, int srcX, int srcY, int w, int h, int x, int y);

private:
    size_t index(int x, int y) const { return ((size_t)y * width + x) * bytesPerPixel(); }
};


/**
 * Converts an image to another channel count and/or depth. Grey expands to RGB, colour reduces
 * to grey by luminance, and a missing alpha channel becomes opaque.
 */
Image convertImage(const Image& image, int channels, int depth);


/**
 * Projects a grid of square tiles onto the ground of an isometric view: each tile becomes a 2:1
 * diamond, isoWidth wide and isoWidth / 2 high, its top-left corner at the top, its top-right
 * corner at the right. Columns run down to the right and rows down to the left, as in Tiled's and
 * Godot's isometric maps. A pixel belongs to the diamond its centre lies in, so with isoWidth a
 * multiple of 4 neighbouring diamonds fit together without gaps or overlaps. Adds an alpha
 * channel for the space around the diamonds.
 *
 * @param square columns x rows square tiles
 * @throws std::invalid_argument if the tiles are not square or isoWidth is not a multiple of 4
 */
Image isometricImage(const Image& square, int columns, int rows, int isoWidth);


/**
 * Makes an image tile: across, it is cross-faded with itself moved by half its width, in a band
 * of `band` pixels at its left and right edges (where its own copy meets it); then the same
 * downwards. The middle keeps the image as it was. band is at most half the smaller side.
 */
Image makeTileable(const Image& image, int band);


/**
 * Width, height, channel count and bit depth of an image file, without decoding its pixels
 */
struct ImageInfo {
    int width = 0;
    int height = 0;
    int channels = 0;
    int depth = 8;
};


/**
 * Reads the dimensions of an image file
 *
 * @throws std::runtime_error if the file cannot be read as an image
 */
ImageInfo probeImage(const fs::path& path);


/**
 * Loads an image file
 *
 * @param path image to load (any format stb_image supports)
 * @param channels channel count to convert to, or 0 to keep the file's own
 * @param depth bit depth to convert to (8 or 16), or 0 to keep the file's own
 * @throws std::runtime_error if the file cannot be read as an image
 */
Image loadImage(const fs::path& path, int channels = 0, int depth = 0);


/**
 * Encodes an image as PNG. Large images are compressed on several threads.
 *
 * @param palette for an indexed PNG: the colours (RGBA) that the image's samples index; the
 *                image must then be 8-bit with one channel
 */
std::vector<unsigned char> encodePng(const Image& image,
                                     const std::vector<std::array<uint8_t, 4>>* palette = nullptr);


/**
 * Writes an image as PNG
 *
 * @throws std::runtime_error if the file cannot be written
 */
void savePng(const Image& image, const fs::path& path);

} // namespace ct

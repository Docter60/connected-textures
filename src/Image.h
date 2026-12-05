/**
 * @file Image.h
 *
 * 8-bit image container plus PNG loading and saving
 */
#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>

namespace ct {

namespace fs = std::filesystem;


/**
 * An 8-bit image with interleaved channels (1 = grey, 2 = grey + alpha, 3 = RGB, 4 = RGBA)
 */
struct Image {
    int width = 0;
    int height = 0;
    int channels = 0;
    std::vector<unsigned char> pixels;

    Image() = default;
    Image(int width, int height, int channels);

    bool empty() const { return pixels.empty(); }

    unsigned char* at(int x, int y) { return pixels.data() + index(x, y); }
    const unsigned char* at(int x, int y) const { return pixels.data() + index(x, y); }

    /**
     * Copies src into this image with its top-left corner at (x, y). Both images must have the
     * same channel count.
     */
    void blit(const Image& src, int x, int y);

private:
    size_t index(int x, int y) const { return ((size_t)y * width + x) * channels; }
};


/**
 * Width, height and channel count of an image file, without decoding its pixels
 */
struct ImageInfo {
    int width = 0;
    int height = 0;
    int channels = 0;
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
 * @throws std::runtime_error if the file cannot be read as an image
 */
Image loadImage(const fs::path& path, int channels = 0);


/**
 * Writes an image as PNG
 *
 * @throws std::runtime_error if the file cannot be written
 */
void savePng(const Image& image, const fs::path& path);

} // namespace ct

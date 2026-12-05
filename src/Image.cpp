/**
 * @file Image.cpp
 *
 * Image implementation file
 */
#include "Image.h"

#include <cstring>
#include <stdexcept>
#include <string>

#include "stb_image.h"
#include "stb_image_write.h"

namespace ct {

Image::Image(int width, int height, int channels)
    : width(width), height(height), channels(channels), pixels((size_t)width * height * channels, 0) {}

void Image::blit(const Image& src, int x, int y) {
    if (src.channels != channels)
        throw std::logic_error("Image::blit: channel counts differ");
    if (x < 0 || y < 0 || x + src.width > width || y + src.height > height)
        throw std::logic_error("Image::blit: source does not fit at the given position");
    size_t rowBytes = (size_t)src.width * channels;
    for (int row = 0; row < src.height; ++row) {
        std::memcpy(at(x, y + row), src.at(0, row), rowBytes);
    }
}

ImageInfo probeImage(const fs::path& path) {
    ImageInfo info;
    if (!stbi_info(path.string().c_str(), &info.width, &info.height, &info.channels)) {
        throw std::runtime_error("Could not read image " + path.string() + ": " + stbi_failure_reason());
    }
    return info;
}

Image loadImage(const fs::path& path, int channels) {
    int width = 0, height = 0, fileChannels = 0;
    unsigned char* data = stbi_load(path.string().c_str(), &width, &height, &fileChannels, channels);
    if (data == nullptr) {
        throw std::runtime_error("Could not load image " + path.string() + ": " + stbi_failure_reason());
    }
    Image image(width, height, channels != 0 ? channels : fileChannels);
    std::memcpy(image.pixels.data(), data, image.pixels.size());
    stbi_image_free(data);
    return image;
}

void savePng(const Image& image, const fs::path& path) {
    if (!stbi_write_png(path.string().c_str(), image.width, image.height, image.channels, image.pixels.data(), 0)) {
        throw std::runtime_error("Could not write image " + path.string());
    }
}

} // namespace ct

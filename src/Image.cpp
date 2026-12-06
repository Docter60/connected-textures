/**
 * @file Image.cpp
 *
 * Image implementation file
 */
#include "Image.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>

#include "Parallel.h"
#include "miniz.h"
#include "stb_image.h"

namespace ct {

Image::Image(int width, int height, int channels, int depth)
    : width(width), height(height), channels(channels), depth(depth),
      pixels((size_t)width * height * channels * (depth / 8), 0) {
    if (depth != 8 && depth != 16)
        throw std::logic_error("Image: depth must be 8 or 16");
}


void Image::blit(const Image& src, int x, int y) {
    blit(src, 0, 0, src.width, src.height, x, y);
}


void Image::blit(const Image& src, int srcX, int srcY, int w, int h, int x, int y) {
    if (src.channels != channels || src.depth != depth)
        throw std::logic_error("Image::blit: channel counts or depths differ");
    if (srcX < 0 || srcY < 0 || srcX + w > src.width || srcY + h > src.height)
        throw std::logic_error("Image::blit: source region is outside the source image");
    if (x < 0 || y < 0 || x + w > width || y + h > height)
        throw std::logic_error("Image::blit: source does not fit at the given position");
    size_t rowBytes = (size_t)w * bytesPerPixel();
    for (int row = 0; row < h; ++row)
        std::memcpy(at(x, y + row), src.at(srcX, srcY + row), rowBytes);
}


Image makeTileable(const Image& image, int band) {
    if (image.empty() || band <= 0)
        return image;
    band = std::min(band, std::min(image.width, image.height) / 2);
    // Weight of the image itself at distance d from the nearest edge: 0 at the edge, 1 past the band
    auto weight = [&](int position, int length) {
        const double d = std::min(position + 0.5, length - position - 0.5);
        const double t = std::clamp(d / band, 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    };
    auto pass = [&](const Image& in, bool across) {
        Image out(in.width, in.height, in.channels, in.depth);
        for (int y = 0; y < in.height; ++y) {
            for (int x = 0; x < in.width; ++x) {
                const int mx = across ? (x + in.width / 2) % in.width : x;
                const int my = across ? y : (y + in.height / 2) % in.height;
                const double w = across ? weight(x, in.width) : weight(y, in.height);
                for (int c = 0; c < in.channels; ++c)
                    out.setSample(x, y, c, (unsigned)std::lround(w * in.sample(x, y, c) + (1.0 - w) * in.sample(mx, my, c)));
            }
        }
        return out;
    };
    return pass(pass(image, true), false);
}


Image isometricImage(const Image& square, int columns, int rows, int isoWidth) {
    if (columns < 1 || rows < 1 || square.width % columns != 0 || square.height % rows != 0 ||
        square.width / columns != square.height / rows)
        throw std::invalid_argument("isometricImage: the image must be a grid of square tiles");
    if (isoWidth < 4 || isoWidth % 4 != 0)
        throw std::invalid_argument("isometricImage: the width of an isometric tile must be a multiple of 4");
    const int size = square.width / columns, halfWidth = isoWidth / 2, halfHeight = isoWidth / 4;
    const int channels = square.channels == 1 || square.channels == 3 ? square.channels + 1 : square.channels;
    const Image source = convertImage(square, channels, square.depth);
    Image out((columns + rows) * halfWidth, (columns + rows) * halfHeight, channels, square.depth);
    const double maxValue = out.maxValue();
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            // Ground position of the pixel centre, in tiles: x = (u - v) * halfWidth + rows * halfWidth
            const double a = (x + 0.5 - rows * halfWidth) / halfWidth, b = (y + 0.5) / halfHeight;
            const double u = 0.5 * (a + b), v = 0.5 * (b - a);
            if (u < 0.0 || v < 0.0 || u >= columns || v >= rows)
                continue;
            // Bilinear sample from the tile the point lies in, never from its neighbours
            const int tileX = (int)u, tileY = (int)v;
            const double sx = std::clamp((u - tileX) * size - 0.5, 0.0, size - 1.0);
            const double sy = std::clamp((v - tileY) * size - 0.5, 0.0, size - 1.0);
            const int x0 = (int)sx, y0 = (int)sy, x1 = std::min(x0 + 1, size - 1), y1 = std::min(y0 + 1, size - 1);
            const double fx = sx - x0, fy = sy - y0;
            const int ox = tileX * size, oy = tileY * size;
            for (int c = 0; c < channels; ++c) {
                const double value = (1 - fy) * ((1 - fx) * source.sample(ox + x0, oy + y0, c) + fx * source.sample(ox + x1, oy + y0, c)) +
                                     fy * ((1 - fx) * source.sample(ox + x0, oy + y1, c) + fx * source.sample(ox + x1, oy + y1, c));
                out.setSample(x, y, c, (unsigned)std::lround(std::clamp(value, 0.0, maxValue)));
            }
        }
    }
    return out;
}


Image convertImage(const Image& image, int channels, int depth) {
    if (image.channels == channels && image.depth == depth)
        return image;
    Image out(image.width, image.height, channels, depth);
    const bool inAlpha = image.channels == 2 || image.channels == 4;
    const bool outAlpha = channels == 2 || channels == 4;
    const int inColor = inAlpha ? image.channels - 1 : image.channels;
    const int outColor = outAlpha ? channels - 1 : channels;
    const unsigned inMax = (unsigned)image.maxValue(), outMax = (unsigned)out.maxValue();
    auto rescale = [&](unsigned v) { return (unsigned)(((uint64_t)v * outMax + inMax / 2) / inMax); };

    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            unsigned rgb[3];
            if (inColor == 1) {
                rgb[0] = rgb[1] = rgb[2] = image.sample(x, y, 0);
            } else {
                for (int c = 0; c < 3; ++c)
                    rgb[c] = image.sample(x, y, c);
            }
            if (outColor == 1) {
                // Rec. 601 luma with the weights stb_image uses
                unsigned luma = (unsigned)((rgb[0] * 77ull + rgb[1] * 150ull + rgb[2] * 29ull + 128) >> 8);
                out.setSample(x, y, 0, rescale(luma));
            } else {
                for (int c = 0; c < 3; ++c)
                    out.setSample(x, y, c, rescale(rgb[c]));
            }
            if (outAlpha)
                out.setSample(x, y, channels - 1, inAlpha ? rescale(image.sample(x, y, image.channels - 1)) : outMax);
        }
    }
    return out;
}


ImageInfo probeImage(const fs::path& path) {
    ImageInfo info;
    const std::string name = path.string();
    if (!stbi_info(name.c_str(), &info.width, &info.height, &info.channels))
        throw std::runtime_error("Could not read image " + name + ": " + stbi_failure_reason());
    info.depth = stbi_is_16_bit(name.c_str()) ? 16 : 8;
    return info;
}


Image loadImage(const fs::path& path, int channels, int depth) {
    const std::string name = path.string();
    const int fileDepth = stbi_is_16_bit(name.c_str()) ? 16 : 8;
    if (depth == 0)
        depth = fileDepth;

    int width = 0, height = 0, fileChannels = 0;
    void* data = fileDepth == 16 && depth == 16 ? (void*)stbi_load_16(name.c_str(), &width, &height, &fileChannels, channels)
                                                : (void*)stbi_load(name.c_str(), &width, &height, &fileChannels, channels);
    if (data == nullptr)
        throw std::runtime_error("Could not load image " + name + ": " + stbi_failure_reason());

    const int loadedDepth = fileDepth == 16 && depth == 16 ? 16 : 8;
    Image image(width, height, channels != 0 ? channels : fileChannels, loadedDepth);
    std::memcpy(image.pixels.data(), data, image.pixels.size());
    stbi_image_free(data);
    return depth == loadedDepth ? image : convertImage(image, image.channels, depth);
}


namespace {

void putBigEndian32(std::vector<unsigned char>& out, uint32_t v) {
    out.push_back((unsigned char)(v >> 24));
    out.push_back((unsigned char)(v >> 16));
    out.push_back((unsigned char)(v >> 8));
    out.push_back((unsigned char)v);
}


void putChunk(std::vector<unsigned char>& out, const char type[4], const unsigned char* data, size_t size) {
    putBigEndian32(out, (uint32_t)size);
    size_t typeStart = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data, data + size);
    mz_ulong crc = mz_crc32(MZ_CRC32_INIT, out.data() + typeStart, size + 4);
    putBigEndian32(out, (uint32_t)crc);
}


int paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}


/**
 * Filters one row for PNG, picking the filter type with the smallest sum of absolute values
 * (the usual heuristic). raw and prior are rows of big-endian samples; prior is null for row 0.
 */
void filterRow(const unsigned char* raw, const unsigned char* prior, size_t rowBytes, size_t bpp, unsigned char* out,
               std::vector<unsigned char>& scratch) {
    scratch.resize(rowBytes);
    long bestScore = -1;
    for (int type = 0; type < 5; ++type) {
        if (!prior && (type == 2 || type == 4))
            continue; // Up and Paeth equal Sub/None on the first row
        long score = 0;
        for (size_t i = 0; i < rowBytes; ++i) {
            int a = i >= bpp ? raw[i - bpp] : 0;
            int b = prior ? prior[i] : 0;
            int c = prior && i >= bpp ? prior[i - bpp] : 0;
            int predicted = 0;
            switch (type) {
            case 1: predicted = a; break;
            case 2: predicted = b; break;
            case 3: predicted = (a + b) / 2; break;
            case 4: predicted = paeth(a, b, c); break;
            default: break;
            }
            unsigned char v = (unsigned char)(raw[i] - predicted);
            scratch[i] = v;
            score += v < 128 ? v : 256 - v;
        }
        if (bestScore < 0 || score < bestScore) {
            bestScore = score;
            out[0] = (unsigned char)type;
            std::memcpy(out + 1, scratch.data(), rowBytes);
        }
    }
}

} // namespace


std::vector<unsigned char> encodePng(const Image& image, const std::vector<std::array<uint8_t, 4>>* palette) {
    static const int colorTypes[] = {0, 0, 4, 2, 6}; // by channel count
    if (image.channels < 1 || image.channels > 4 || image.width <= 0 || image.height <= 0)
        throw std::invalid_argument("encodePng: unsupported image");
    if (palette && (image.channels != 1 || image.depth != 8 || palette->empty() || palette->size() > 256))
        throw std::invalid_argument("encodePng: an indexed image needs one 8-bit channel and 1 to 256 colours");

    const size_t bpp = image.bytesPerPixel();
    const size_t rowBytes = (size_t)image.width * bpp;
    const size_t stride = rowBytes + 1;
    const int height = image.height;

    // PNG stores 16-bit samples big-endian
    auto rawRow = [&](int y, std::vector<unsigned char>& buffer) -> const unsigned char* {
        const unsigned char* row = image.at(0, y);
        if (image.depth == 8)
            return row;
        buffer.resize(rowBytes);
        for (size_t i = 0; i < rowBytes; i += 2) {
            uint16_t v;
            std::memcpy(&v, row + i, 2);
            buffer[i] = (unsigned char)(v >> 8);
            buffer[i + 1] = (unsigned char)v;
        }
        return buffer.data();
    };

    // Split the rows into bands that are filtered and compressed independently. Each band is a
    // raw deflate stream ending on a byte boundary (a sync flush), so the bands concatenate into
    // one valid stream, as pigz does. Small images use one band.
    const size_t bandTarget = 1u << 20; // about 1 MiB of image data per band
    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    int bandRows = (int)std::max<size_t>(1, bandTarget / stride);
    int bands = (height + bandRows - 1) / bandRows;
    if (bands > 1 && (unsigned)bands < threads) {
        bands = (int)std::min<unsigned>(threads, (unsigned)height);
        bandRows = (height + bands - 1) / bands;
        bands = (height + bandRows - 1) / bandRows;
    }

    std::vector<unsigned char> filtered((size_t)height * stride);
    std::vector<std::vector<unsigned char>> compressed(bands);
    parallelFor(bands, [&](int band) {
        const int y0 = band * bandRows, y1 = std::min(height, y0 + bandRows);
        std::vector<unsigned char> current, previous, scratch;
        for (int y = y0; y < y1; ++y) {
            const unsigned char* raw = rawRow(y, current);
            const unsigned char* prior = nullptr;
            if (y > 0 && image.depth == 8)
                prior = image.at(0, y - 1);
            else if (y > 0)
                prior = y > y0 ? previous.data() : rawRow(y - 1, previous); // converted last time round
            filterRow(raw, prior, rowBytes, bpp, filtered.data() + (size_t)y * stride, scratch);
            std::swap(current, previous);
        }

        mz_stream stream{};
        if (mz_deflateInit2(&stream, 6, MZ_DEFLATED, -MZ_DEFAULT_WINDOW_BITS, 9, MZ_DEFAULT_STRATEGY) != MZ_OK)
            throw std::runtime_error("encodePng: could not start compression");
        const size_t inSize = (size_t)(y1 - y0) * stride;
        std::vector<unsigned char>& out = compressed[band];
        out.resize(mz_deflateBound(&stream, (mz_ulong)inSize) + 64);
        stream.next_in = filtered.data() + (size_t)y0 * stride;
        stream.avail_in = (unsigned)inSize;
        stream.next_out = out.data();
        stream.avail_out = (unsigned)out.size();
        int status = mz_deflate(&stream, band == bands - 1 ? MZ_FINISH : MZ_SYNC_FLUSH);
        bool ok = band == bands - 1 ? status == MZ_STREAM_END : status == MZ_OK && stream.avail_in == 0;
        out.resize(stream.total_out);
        mz_deflateEnd(&stream);
        if (!ok)
            throw std::runtime_error("encodePng: compression failed");
    });

    // zlib wrapper: header, the concatenated deflate data, then the Adler-32 of the filtered data
    std::vector<unsigned char> zlib = {0x78, 0x9C};
    for (const std::vector<unsigned char>& part : compressed)
        zlib.insert(zlib.end(), part.begin(), part.end());
    putBigEndian32(zlib, (uint32_t)mz_adler32(MZ_ADLER32_INIT, filtered.data(), filtered.size()));

    std::vector<unsigned char> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    std::vector<unsigned char> header;
    putBigEndian32(header, (uint32_t)image.width);
    putBigEndian32(header, (uint32_t)image.height);
    header.push_back((unsigned char)image.depth);
    header.push_back((unsigned char)(palette ? 3 : colorTypes[image.channels]));
    header.push_back(0); // deflate
    header.push_back(0); // adaptive filtering
    header.push_back(0); // not interlaced
    putChunk(png, "IHDR", header.data(), header.size());
    if (palette) {
        std::vector<unsigned char> colors, alphas;
        size_t lastTranslucent = 0;
        for (size_t i = 0; i < palette->size(); ++i) {
            const auto& c = (*palette)[i];
            colors.insert(colors.end(), {c[0], c[1], c[2]});
            alphas.push_back(c[3]);
            if (c[3] < 255)
                lastTranslucent = i + 1;
        }
        putChunk(png, "PLTE", colors.data(), colors.size());
        if (lastTranslucent > 0)
            putChunk(png, "tRNS", alphas.data(), lastTranslucent);
    }
    const size_t chunkSize = 1u << 24;
    for (size_t offset = 0; offset < zlib.size(); offset += chunkSize)
        putChunk(png, "IDAT", zlib.data() + offset, std::min(chunkSize, zlib.size() - offset));
    putChunk(png, "IEND", nullptr, 0);
    return png;
}


void savePng(const Image& image, const fs::path& path) {
    std::vector<unsigned char> png = encodePng(image);
    std::ofstream out(path, std::ios::binary);
    if (out)
        out.write((const char*)png.data(), (std::streamsize)png.size());
    if (!out)
        throw std::runtime_error("Could not write image " + path.string());
}

} // namespace ct

/**
 * @file Palette.cpp
 */
#include "Palette.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

#include "Parallel.h"

namespace ct {

namespace {

std::string lowerExtension(const fs::path& path) {
    std::string ext = path.extension().string();
    for (char& c : ext)
        c = (char)std::tolower((unsigned char)c);
    return ext;
}


bool isHex(const std::string& text) {
    return !text.empty() && text.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
}


uint8_t hexByte(const std::string& text, size_t at) {
    return (uint8_t)std::stoi(text.substr(at, 2), nullptr, 16);
}


std::string trimmed(const std::string& text) {
    const size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
        return "";
    return text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}


struct Lab {
    float l, a, b;
};

float srgbToLinear(int v) {
    const double c = v / 255.0;
    return (float)(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
}

/** OKLab (Björn Ottosson, 2020) of an 8-bit sRGB colour */
Lab oklab(const uint8_t* rgb) {
    static const std::array<float, 256> linear = [] {
        std::array<float, 256> table{};
        for (int i = 0; i < 256; ++i)
            table[i] = srgbToLinear(i);
        return table;
    }();
    const float r = linear[rgb[0]], g = linear[rgb[1]], b = linear[rgb[2]];
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}


/** An image as 8-bit RGBA */
Image rgba8(const Image& image) {
    return image.channels == 4 && image.depth == 8 ? image : convertImage(image, 4, 8);
}

} // namespace


Palette loadPalette(const fs::path& path) {
    const std::string ext = lowerExtension(path);
    Palette palette;
    if (ext == ".gpl" || ext == ".txt" || ext == ".hex") {
        std::ifstream in(path);
        if (!in)
            throw std::runtime_error("Could not read palette " + path.string());
        std::string line;
        while (std::getline(in, line)) {
            line = trimmed(line);
            if (line.empty() || line[0] == ';')
                continue;
            const bool hexColor = line[0] == '#' && isHex(line.substr(1)) && (line.size() == 7 || line.size() == 9);
            if (line[0] == '#' && (ext == ".gpl" || !hexColor))
                continue;
            if (ext == ".gpl") {
                if (line.rfind("GIMP Palette", 0) == 0 || line.rfind("Name:", 0) == 0 || line.rfind("Columns:", 0) == 0)
                    continue;
                std::istringstream fields(line);
                int r, g, b;
                if (!(fields >> r >> g >> b) || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255)
                    throw std::runtime_error("Bad colour \"" + line + "\" in palette " + path.string());
                palette.colors.push_back({(uint8_t)r, (uint8_t)g, (uint8_t)b, 255});
            } else {
                // paint.net: AARRGGBB; hex lists: RRGGBB, perhaps with a #
                std::string hex = line[0] == '#' ? line.substr(1) : line;
                if (!isHex(hex) || (hex.size() != 6 && hex.size() != 8))
                    throw std::runtime_error("Bad colour \"" + line + "\" in palette " + path.string());
                if (hex.size() == 8)
                    palette.colors.push_back({hexByte(hex, 2), hexByte(hex, 4), hexByte(hex, 6), hexByte(hex, 0)});
                else
                    palette.colors.push_back({hexByte(hex, 0), hexByte(hex, 2), hexByte(hex, 4), 255});
            }
        }
    } else {
        // An image: its distinct colours, in the order they first appear
        const Image image = rgba8(loadImage(path));
        std::unordered_map<uint32_t, bool> seen;
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const uint8_t* p = image.at(x, y);
                uint32_t key = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
                if (seen.emplace(key, true).second) {
                    palette.colors.push_back({p[0], p[1], p[2], p[3]});
                    if (palette.colors.size() > 256)
                        throw std::runtime_error("The palette image " + path.string() + " has more than 256 colours");
                }
            }
        }
    }
    if (palette.colors.empty())
        throw std::runtime_error("No colours in palette " + path.string());
    if (palette.colors.size() > 256)
        throw std::runtime_error("The palette " + path.string() + " has more than 256 colours");
    return palette;
}


Palette makePalette(const std::vector<const Image*>& images, int count) {
    if (count < 2 || count > 256)
        throw std::invalid_argument("A palette needs 2 to 256 colours");
    // Opaque pixels, sampled evenly if there are very many
    size_t total = 0;
    for (const Image* image : images)
        total += (size_t)image->width * image->height;
    const size_t stride = std::max<size_t>(1, total / (1u << 20));
    std::vector<std::array<uint8_t, 3>> pixels;
    bool transparent = false;
    size_t counter = 0;
    for (const Image* source : images) {
        const Image image = rgba8(*source);
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x, ++counter) {
                const uint8_t* p = image.at(x, y);
                if (p[3] < 128) {
                    transparent = true;
                    continue;
                }
                if (counter % stride == 0)
                    pixels.push_back({p[0], p[1], p[2]});
            }
        }
    }
    const int colors = count - (transparent ? 1 : 0);

    // Median cut: split the box with the widest channel range at its median until there are enough
    struct Box {
        size_t begin, end;
        int channel = 0, range = 0;
    };
    auto measure = [&](Box& box) {
        uint8_t low[3] = {255, 255, 255}, high[3] = {0, 0, 0};
        for (size_t i = box.begin; i < box.end; ++i)
            for (int c = 0; c < 3; ++c) {
                low[c] = std::min(low[c], pixels[i][c]);
                high[c] = std::max(high[c], pixels[i][c]);
            }
        box.range = -1;
        for (int c = 0; c < 3; ++c) {
            if (high[c] - low[c] > box.range) {
                box.range = high[c] - low[c];
                box.channel = c;
            }
        }
    };
    std::vector<Box> boxes;
    if (!pixels.empty()) {
        boxes.push_back({0, pixels.size()});
        measure(boxes[0]);
    }
    while ((int)boxes.size() < colors) {
        auto widest = std::max_element(boxes.begin(), boxes.end(),
                                       [](const Box& a, const Box& b) { return a.range < b.range; });
        if (widest == boxes.end() || widest->range <= 0 || widest->end - widest->begin < 2)
            break;
        Box box = *widest;
        const size_t middle = box.begin + (box.end - box.begin) / 2;
        const int channel = box.channel;
        std::nth_element(pixels.begin() + box.begin, pixels.begin() + middle, pixels.begin() + box.end,
                         [&](const auto& a, const auto& b) { return a[channel] < b[channel]; });
        Box first{box.begin, middle}, second{middle, box.end};
        measure(first);
        measure(second);
        *widest = first;
        boxes.push_back(second);
    }

    Palette palette;
    for (const Box& box : boxes) {
        double sum[3] = {0, 0, 0};
        for (size_t i = box.begin; i < box.end; ++i)
            for (int c = 0; c < 3; ++c)
                sum[c] += pixels[i][c];
        const double n = (double)(box.end - box.begin);
        std::array<uint8_t, 4> color{(uint8_t)std::lround(sum[0] / n), (uint8_t)std::lround(sum[1] / n),
                                     (uint8_t)std::lround(sum[2] / n), 255};
        if (std::find(palette.colors.begin(), palette.colors.end(), color) == palette.colors.end())
            palette.colors.push_back(color);
    }
    if (transparent || palette.colors.empty())
        palette.colors.push_back({0, 0, 0, 0});
    return palette;
}


Image paletteIndices(const Image& source, Palette& palette) {
    if (palette.colors.empty())
        throw std::invalid_argument("paletteIndices: the palette is empty");
    const Image image = rgba8(source);
    std::vector<Lab> labs;
    std::vector<int> opaque;
    int clear = -1;
    for (size_t i = 0; i < palette.colors.size(); ++i) {
        if (palette.colors[i][3] >= 128) {
            labs.push_back(oklab(palette.colors[i].data()));
            opaque.push_back((int)i);
        } else if (clear < 0 && palette.colors[i][3] == 0) {
            clear = (int)i;
        }
    }
    if (opaque.empty())
        throw std::invalid_argument("paletteIndices: the palette has no opaque colours");
    bool needsClear = false;
    for (int y = 0; y < image.height && !needsClear; ++y)
        for (int x = 0; x < image.width && !needsClear; ++x)
            needsClear = image.at(x, y)[3] < 128;
    if (needsClear && clear < 0) {
        if (palette.colors.size() >= 256)
            throw std::invalid_argument("The image has transparent pixels but the palette is full (256 colours)");
        clear = (int)palette.colors.size();
        palette.colors.push_back({0, 0, 0, 0});
    }

    Image indices(image.width, image.height, 1, 8);
    const int bandRows = 16;
    parallelFor((image.height + bandRows - 1) / bandRows, [&](int band) {
        std::unordered_map<uint32_t, uint8_t> cache;
        for (int y = band * bandRows; y < std::min(image.height, (band + 1) * bandRows); ++y) {
            for (int x = 0; x < image.width; ++x) {
                const uint8_t* p = image.at(x, y);
                if (p[3] < 128) {
                    indices.at(x, y)[0] = (uint8_t)clear;
                    continue;
                }
                const uint32_t key = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
                auto found = cache.find(key);
                if (found != cache.end()) {
                    indices.at(x, y)[0] = found->second;
                    continue;
                }
                const Lab lab = oklab(p);
                float best = std::numeric_limits<float>::max();
                int bestIndex = 0;
                for (size_t i = 0; i < labs.size(); ++i) {
                    const float dl = lab.l - labs[i].l, da = lab.a - labs[i].a, db = lab.b - labs[i].b;
                    const float d = dl * dl + da * da + db * db;
                    if (d < best) {
                        best = d;
                        bestIndex = opaque[i];
                    }
                }
                cache.emplace(key, (uint8_t)bestIndex);
                indices.at(x, y)[0] = (uint8_t)bestIndex;
            }
        }
    });
    return indices;
}


Image paletteImage(const Image& indices, const Palette& palette) {
    bool alpha = false;
    for (const auto& c : palette.colors)
        alpha = alpha || c[3] < 255;
    const int channels = alpha ? 4 : 3;
    Image out(indices.width, indices.height, channels, 8);
    for (int y = 0; y < indices.height; ++y) {
        for (int x = 0; x < indices.width; ++x) {
            const auto& c = palette.colors.at(indices.at(x, y)[0]);
            std::copy(c.begin(), c.begin() + channels, out.at(x, y));
        }
    }
    return out;
}


void saveIndexedPng(const Image& indices, const Palette& palette, const fs::path& path) {
    std::vector<unsigned char> png = encodePng(indices, &palette.colors);
    std::ofstream out(path, std::ios::binary);
    if (out)
        out.write((const char*)png.data(), (std::streamsize)png.size());
    if (!out)
        throw std::runtime_error("Could not write image " + path.string());
}

} // namespace ct

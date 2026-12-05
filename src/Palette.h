/**
 * @file Palette.h
 *
 * Colour palettes for pixel art: load a palette or make one from images, snap images to it, and
 * write indexed (palette) PNG files
 */
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "Image.h"

namespace ct {

namespace fs = std::filesystem;

/** Up to 256 colours, as 8-bit red, green, blue and alpha */
struct Palette {
    std::vector<std::array<uint8_t, 4>> colors;
};


/**
 * Loads a palette: a GIMP palette (.gpl), a paint.net palette (.txt, AARRGGBB), a list of hex
 * colours (.hex, one RRGGBB per line), or any image, whose distinct colours become the palette
 * (as palette images from Lospec are)
 *
 * @throws std::runtime_error if the file cannot be read, has no colours or more than 256
 */
Palette loadPalette(const fs::path& path);


/**
 * A palette of at most `count` colours for images, by median cut over their opaque pixels. Adds a
 * transparent colour if the images have transparent pixels.
 */
Palette makePalette(const std::vector<const Image*>& images, int count);


/**
 * Snaps an image to a palette: an 8-bit, one-channel image of palette indices, picking for every
 * pixel the perceptually nearest colour (in OKLab). Pixels under half opacity take a transparent
 * palette colour, which is added to the palette if it has none.
 *
 * @throws std::invalid_argument if a transparent colour is needed and the palette is full
 */
Image paletteIndices(const Image& image, Palette& palette);


/** An image of palette indices in colour: 8-bit RGB, or RGBA if the palette has transparency */
Image paletteImage(const Image& indices, const Palette& palette);


/** Writes an image of palette indices as an indexed PNG */
void saveIndexedPng(const Image& indices, const Palette& palette, const fs::path& path);

} // namespace ct

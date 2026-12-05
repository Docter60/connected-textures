/**
 * @file CApi.cpp
 *
 * C API implementation file: wraps the C++ library and turns exceptions into error results
 */
#include "connected_textures.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "Settings.h"
#include "TileSet.h"
#include "Version.h"

struct ct_settings {
    ct::Settings settings;
};

struct ct_tileset {
    ct::TileSet set;
    ct::Layout layout;
};

namespace {

thread_local std::string lastError;


/** Runs f, returning its result, or `failed` after recording the exception's message */
template <typename F, typename R>
R guarded(F&& f, R failed) {
    try {
        lastError.clear();
        return f();
    } catch (const std::exception& e) {
        lastError = e.what();
    } catch (...) {
        lastError = "unknown error";
    }
    return failed;
}


ct::Image toImage(const ct_image* image) {
    if (!image || !image->pixels || image->width <= 0 || image->height <= 0)
        throw std::invalid_argument("missing or empty image");
    if (image->channels < 1 || image->channels > 4 || (image->depth != 8 && image->depth != 16))
        throw std::invalid_argument("images need 1 to 4 channels and a depth of 8 or 16");
    ct::Image out(image->width, image->height, image->channels, image->depth);
    std::memcpy(out.pixels.data(), image->pixels, out.pixels.size());
    return out;
}


void fromImage(const ct::Image& image, ct_image* out) {
    if (!out)
        throw std::invalid_argument("missing output image");
    void* pixels = std::malloc(image.pixels.size());
    if (!pixels)
        throw std::bad_alloc();
    std::memcpy(pixels, image.pixels.data(), image.pixels.size());
    *out = {image.width, image.height, image.channels, image.depth, pixels};
}

} // namespace


extern "C" {

const char* ct_version(void) {
    return ct::version();
}


const char* ct_last_error(void) {
    return lastError.c_str();
}


ct_settings* ct_settings_new(void) {
    return guarded([] { return new ct_settings(); }, (ct_settings*)nullptr);
}


void ct_settings_free(ct_settings* settings) {
    delete settings;
}


int ct_settings_set(ct_settings* settings, const char* key, const char* value) {
    return guarded(
        [&] {
            if (!settings || !key || !value)
                throw std::invalid_argument("missing settings, key or value");
            ct::applySetting(settings->settings, key, value);
            return 1;
        },
        0);
}


int ct_settings_load(ct_settings* settings, const char* path) {
    return guarded(
        [&] {
            if (!settings || !path)
                throw std::invalid_argument("missing settings or path");
            ct::loadSettingsFile(settings->settings, path);
            return 1;
        },
        0);
}


int ct_load_image(const char* path, int channels, int depth, ct_image* out) {
    return guarded(
        [&] {
            if (!path)
                throw std::invalid_argument("missing path");
            fromImage(ct::loadImage(path, channels, depth), out);
            return 1;
        },
        0);
}


int ct_save_png(const ct_image* image, const char* path) {
    return guarded(
        [&] {
            if (!path)
                throw std::invalid_argument("missing path");
            ct::savePng(toImage(image), path);
            return 1;
        },
        0);
}


void ct_image_free(ct_image* image) {
    if (image) {
        std::free(image->pixels);
        *image = {0, 0, 0, 0, nullptr};
    }
}


ct_tileset* ct_generate(const ct_image* top, const ct_image* bottom, const ct_settings* settings, const char* layout,
                        int variants, uint64_t seed) {
    return guarded(
        [&] {
            std::optional<ct::Layout> found = ct::findLayout(layout ? layout : "dual");
            if (!found)
                throw std::invalid_argument(std::string("unknown layout \"") + layout + "\"");
            const ct::LayoutInfo& info = ct::layoutInfo(*found);
            if (variants > 1 && !info.variants)
                throw std::invalid_argument(std::string("the ") + info.name + " layout cannot hold several variants");

            ct::Image a = toImage(top), b = toImage(bottom);
            const int channels = std::max(a.channels, b.channels), depth = std::max(a.depth, b.depth);
            ct::TileSetInputs inputs;
            inputs.top = ct::convertImage(a, channels, depth);
            inputs.bottom = ct::convertImage(b, channels, depth);
            if (inputs.top.width != inputs.bottom.width || inputs.top.height != inputs.bottom.height)
                throw std::invalid_argument("the textures must be the same size");

            const ct::Settings defaults;
            const ct::Settings& s = settings ? settings->settings : defaults;
            std::vector<std::string> warnings;
            ct::TileSetOptions options;
            options.params = ct::resolveSettings(s, inputs.top.width, inputs.top.height, warnings);
            options.seed = seed;
            options.kind = info.kind;
            options.variants = variants;
            options.colorSpace = s.colorSpace;
            options.weights = ct::weightOptions(s);

            auto result = std::make_unique<ct_tileset>();
            result->set = ct::generateTileSet(inputs, options);
            result->layout = *found;
            return result.release();
        },
        (ct_tileset*)nullptr);
}


void ct_tileset_free(ct_tileset* set) {
    delete set;
}


int ct_compose_sheet(const ct_tileset* set, int layer, ct_image* out) {
    return guarded(
        [&] {
            if (!set)
                throw std::invalid_argument("missing tile set");
            fromImage(ct::composeSheet(set->set, set->layout, layer), out);
            return 1;
        },
        0);
}


int ct_render_map(const ct_tileset* set, const char* const* rows, int row_count, ct_image* out) {
    return guarded(
        [&] {
            if (!set || !rows || row_count < 0)
                throw std::invalid_argument("missing tile set or rows");
            std::vector<std::string> grid(rows, rows + row_count);
            fromImage(ct::renderMap(set->set, grid), out);
            return 1;
        },
        0);
}


int ct_tile_count(const ct_tileset* set) {
    return set ? (int)set->set.ids.size() : 0;
}


int ct_tile_id(const ct_tileset* set, int index) {
    if (!set || index < 0 || index >= (int)set->set.ids.size())
        return -1;
    return set->set.ids[index];
}


int ct_tile_image(const ct_tileset* set, int id, int variant, int layer, ct_image* out) {
    return guarded(
        [&] {
            if (!set)
                throw std::invalid_argument("missing tile set");
            fromImage(set->set.layerImage(id, variant, layer), out);
            return 1;
        },
        0);
}

} // extern "C"

/**
 * @file connected_textures.h
 *
 * C API of the connected textures library, for engines, tools and other languages.
 *
 * Typical use:
 *
 *     ct_settings* settings = ct_settings_new();
 *     ct_settings_set(settings, "roughness", "0.12");
 *     ct_image top = ..., bottom = ...;            // or ct_load_image()
 *     ct_tileset* set = ct_generate(&top, &bottom, settings, "dual", 1, 42);
 *     ct_image sheet;
 *     ct_compose_sheet(set, 0, &sheet);
 *     ct_save_png(&sheet, "terrain.png");
 *     ct_image_free(&sheet);
 *     ct_tileset_free(set);
 *     ct_settings_free(settings);
 *
 * Functions that can fail return 0 (or NULL) on failure; ct_last_error() then describes the
 * failure. Errors are kept per thread.
 */
#ifndef CONNECTED_TEXTURES_H
#define CONNECTED_TEXTURES_H

#include <stdint.h>

#if defined(_WIN32) && defined(CT_SHARED)
#if defined(CT_BUILDING_LIBRARY)
#define CT_API __declspec(dllexport)
#else
#define CT_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) && defined(CT_SHARED)
#define CT_API __attribute__((visibility("default")))
#else
#define CT_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * An image with interleaved channels (1 = grey, 2 = grey + alpha, 3 = RGB, 4 = RGBA) and 8 or 16
 * bits per sample (16-bit samples are native-endian uint16_t). Rows are tightly packed.
 * Images returned by the library own their pixels; release them with ct_image_free().
 */
typedef struct ct_image {
    int width;
    int height;
    int channels;
    int depth;
    void* pixels;
} ct_image;

/** Generation settings, set by the same keys as settings files and command-line options */
typedef struct ct_settings ct_settings;

/** A generated tile set */
typedef struct ct_tileset ct_tileset;

/** Version of the library, such as "1.0.0" */
CT_API const char* ct_version(void);

/** Description of the last failure on this thread, or "" */
CT_API const char* ct_last_error(void);

/** Settings with every value at its default */
CT_API ct_settings* ct_settings_new(void);
CT_API void ct_settings_free(ct_settings* settings);

/**
 * Sets one setting, such as ("seam", "0.4"), ("blend", "6px") or ("curve", "fractal")
 *
 * @return 1 on success, 0 for an unknown key or invalid value
 */
CT_API int ct_settings_set(ct_settings* settings, const char* key, const char* value);

/** Applies a settings file. @return 1 on success, 0 on failure */
CT_API int ct_settings_load(ct_settings* settings, const char* path);

/**
 * Loads an image file (PNG, JPEG, BMP, TGA, ...)
 *
 * @param channels channel count to convert to, or 0 to keep the file's
 * @param depth 8 or 16 to convert to, or 0 to keep the file's
 * @return 1 on success, 0 on failure
 */
CT_API int ct_load_image(const char* path, int channels, int depth, ct_image* out);

/** Writes an image as PNG. @return 1 on success, 0 on failure */
CT_API int ct_save_png(const ct_image* image, const char* path);

/** Releases an image returned by the library and clears it */
CT_API void ct_image_free(ct_image* image);

/**
 * Generates a tile set. The textures must be the same size; they are converted to the larger
 * channel count and depth of the two.
 *
 * @param layout sheet layout: "dual", "legacy", "blob", "gamemaker", "gamemaker16", "rpgmaker" or
 *        "rpgmaker-xp"; it also decides the kind of tiles (corner or blob)
 * @param variants versions of every tile (1 or more)
 * @return the tile set, or NULL on failure
 */
CT_API ct_tileset* ct_generate(const ct_image* top, const ct_image* bottom, const ct_settings* settings,
                               const char* layout, int variants, uint64_t seed);

/**
 * Generates a tile set from two to eight terrains, lowest first. A NULL texture is a
 * transparent terrain. Corner layouts get a tile for every combination of terrains; blob
 * layouts with more than two terrains are layered (see the README).
 *
 * @return the tile set, or NULL on failure
 */
CT_API ct_tileset* ct_generate_terrains(const ct_image* const* terrains, int count, const ct_settings* settings,
                                        const char* layout, int variants, uint64_t seed);

CT_API void ct_tileset_free(ct_tileset* set);

/**
 * Arranges the tile set in a sheet of its layout
 *
 * @param layer 0 for the colour textures, or -1 for the weight mask (16-bit grey, white = top)
 * @return 1 on success, 0 on failure
 */
CT_API int ct_compose_sheet(const ct_tileset* set, int layer, ct_image* out);

/**
 * Renders a map. Each of the `rows` strings marks top texture with 'X' (or anything but '.' and
 * ' '); see ct::renderMap for how corner and blob tile sets read them.
 *
 * @return 1 on success, 0 on failure
 */
CT_API int ct_render_map(const ct_tileset* set, const char* const* rows, int row_count, ct_image* out);

/**
 * Number of tiles in a variant, and the id of each. Ids are corner masks (0-15) for corner tile
 * sets of two terrains, or neighbour masks (0-255, and 256 for the plain bottom tile) for blob
 * tile sets; see ct::TileSet for sets of more terrains and crossings.
 */
CT_API int ct_tile_count(const ct_tileset* set);
CT_API int ct_tile_id(const ct_tileset* set, int index);

/** Copies one tile's image. @return 1 on success, 0 on failure */
CT_API int ct_tile_image(const ct_tileset* set, int id, int variant, int layer, ct_image* out);

#ifdef __cplusplus
}
#endif

#endif

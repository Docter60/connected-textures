/*
 * Tests the C API from C, which also checks that the header compiles as C.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "connected_textures.h"

static int failures = 0;

#define CHECK(condition)                                                                      \
    do {                                                                                      \
        if (!(condition)) {                                                                   \
            ++failures;                                                                       \
            fprintf(stderr, "%s:%d: CHECK failed: %s (%s)\n", __FILE__, __LINE__, #condition, \
                    ct_last_error());                                                         \
        }                                                                                     \
    } while (0)

static ct_image solid(int size, unsigned char value) {
    ct_image image;
    image.width = size;
    image.height = size;
    image.channels = 3;
    image.depth = 8;
    image.pixels = malloc((size_t)size * size * 3);
    memset(image.pixels, value, (size_t)size * size * 3);
    return image;
}

int main(void) {
    ct_image top = solid(32, 255), bottom = solid(32, 0), sheet, tile;
    ct_settings* settings = ct_settings_new();
    ct_tileset* set;
    const char* rows[] = {"...", ".X.", "..."};

    CHECK(strlen(ct_version()) > 0);
    CHECK(ct_settings_set(settings, "blend", "4px"));
    CHECK(ct_settings_set(settings, "curve", "wave"));
    CHECK(!ct_settings_set(settings, "curve", "zigzag"));
    CHECK(strstr(ct_last_error(), "curve") != NULL);
    CHECK(!ct_settings_set(settings, "nonsense", "1"));

    set = ct_generate(&top, &bottom, settings, "dual", 2, 7);
    CHECK(set != NULL);
    if (set) {
        CHECK(ct_tile_count(set) == 16 && ct_tile_id(set, 5) == 5 && ct_tile_id(set, 16) == -1);
        CHECK(ct_compose_sheet(set, 0, &sheet));
        CHECK(sheet.width == 256 && sheet.height == 128 && sheet.channels == 3 && sheet.depth == 8);
        ct_image_free(&sheet);
        CHECK(sheet.pixels == NULL);
        CHECK(ct_tile_image(set, 15, 1, 0, &tile));
        CHECK(((unsigned char*)tile.pixels)[0] == 255);
        ct_image_free(&tile);
        CHECK(!ct_tile_image(set, 15, 2, 0, &tile)); /* no third variant */
        CHECK(ct_render_map(set, rows, 3, &sheet) && sheet.width == 64);
        ct_image_free(&sheet);
        ct_tileset_free(set);
    }

    CHECK(ct_generate(&top, &bottom, settings, "legacy", 2, 7) == NULL); /* no variants in legacy */
    CHECK(ct_generate(&top, NULL, settings, "dual", 1, 7) == NULL);
    CHECK(ct_generate(&top, &bottom, settings, "hexagons", 1, 7) == NULL);

    set = ct_generate(&top, &bottom, NULL, "blob", 1, 1);
    CHECK(set != NULL && ct_tile_count(set) == 48);
    ct_tileset_free(set);

    ct_settings_free(settings);
    free(top.pixels);
    free(bottom.pixels);
    if (failures == 0)
        printf("C API: all tests passed\n");
    return failures == 0 ? 0 : 1;
}

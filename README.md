# Connected Textures

Generates seamless connected (transition) tiles from two textures: give it a top texture, such as
grass, and a bottom texture, such as dirt. It produces every tile needed to draw any shape of
grass on dirt, with irregular, natural-looking edges between them.

| Top texture | Bottom texture |
|---|---|
| ![Top texture](demo/grass.png) | ![Bottom texture](demo/dirt.png) |

**Generated tile sheet** (`demo/out.png`):

![Tile sheet](demo/out.png)

**A map drawn with those tiles** (`--preview`, shown at half size):

![Preview map](demo/preview.png)

It can also:

* lay the tiles out for **GameMaker** (47-tile and 16-tile auto tiles, plus a script for GameMaker
  1), **RPG Maker** (MV, MZ, VX, VX Ace and XP autotiles), **Tiled** and **Godot 4**, and write
  the files that set up automatic painting in them;
* make several variants of every tile in one sheet, to hide repetition;
* blend normal, height and other maps along exactly the same seams, and write the blend mask;
* blend by height, so that stones poke through grass, and make hard-edged or dithered pixel-art
  transitions;
* read and write 16-bit images;
* be used as a library from C, C++ or Python.

## How it works

Each tile is described by its four corners, each of which is either top or bottom texture. That
gives 16 combinations, and together those 16 tiles can draw any map. Wherever a tile edge runs
between a top corner and a bottom corner, the seam between the textures crosses that edge at a
fixed point (the `seam` setting, measured from the top corner). Because every tile sharing an edge
uses the same crossing point, neighbouring tiles always line up.

Inside each tile the seam wanders randomly: as a random walk pinned to end where it started (a
Brownian bridge), as a sum of sine waves, or as layered (fractal) noise. The wandering fades to
zero near the edges the seam crosses, and the seam never comes within the blend distance of any
other tile edge. As a result, the pixels along every tile border are identical in all tiles, and
the seams cannot be seen. Each pixel's mix of the two textures depends on its distance to the
seam, and colours are mixed in linear light.

Blob tiles (used by GameMaker and RPG Maker, see [Tile layouts](#tile-layouts)) are drawn one per
map cell instead of between four map points. Each one is assembled from four half-size corner
tiles, so they connect just as seamlessly.

Generation is deterministic: the same seed and settings always produce the same tiles. The random
numbers do not depend on the compiler's standard library, so other platforms give the same seams,
apart from possible rounding differences in single pixels. Tiles are generated in parallel.

## Getting it

Prebuilt programs for Linux, macOS and Windows are attached to each
[release](../../releases). Each archive holds the `ct` program, the library, its C header, the
CMake package and the Python module.

### Building from source

Requires CMake 3.16 or newer and a C++17 compiler (GCC, Clang or MSVC). There are no other
dependencies; [stb_image](https://github.com/nothings/stb) and
[miniz](https://github.com/richgel999/miniz) are included in `third_party/`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The program is `build/ct` (`build\Release\ct.exe` with Visual Studio). To install the program,
library, header, CMake package and Python module:

```
cmake --install build --prefix /path/to/install
```

Configure with `-DCT_BUILD_SHARED=OFF` to skip the shared library (and the Python module, which
needs it), or with `-DCT_SANITIZE=ON` to build with AddressSanitizer and
UndefinedBehaviorSanitizer (GCC and Clang).

To run the tests:

```
ctest --test-dir build --build-config Release --output-on-failure
```

Some tests compare generated tiles with reference images in `test/golden/`. After a change that
is meant to alter the output, rewrite them by running `CT_UPDATE_GOLDEN=1 build/ct_tests`, check
the new images, and commit them.

## Usage

```
ct -t <top-image> -b <bottom-image> -o <output.png> [options]
```

For example, to generate the demo sheet and a preview map:

```
./build/ct -t demo/grass.png -b demo/dirt.png -o out.png --preview preview.png
```

The seed used is printed, so a result you like can be reproduced with `--seed`. To compare a few
results, use `--count 5`.

Inputs can be any format stb_image reads (PNG, JPEG, BMP, TGA and more), with 8 or 16 bits per
sample. The two textures must be the same size, and should already tile seamlessly on their own.
If they differ in channels or depth, the smaller one is converted. The output is PNG with the same
channels and depth as the inputs unless `--depth` says otherwise.

| Option | Description |
|---|---|
| `-t`, `--top <path>` | Top texture (inside the connected area). Required. |
| `-b`, `--bottom <path>` | Bottom texture (outside it). Required; same size as the top texture. |
| `-o`, `--output <path>` | PNG file to write the tile sheet to. Required. |
| `-s`, `--settings <path>` | Settings file. Without it, `./settings.txt` is used if it exists. |
| `--seed <n>` | Random seed. The same seed and settings give the same tiles. |
| `--layout <name>` | Sheet arrangement: `dual` (default), `legacy`, `blob`, `gamemaker`, `gamemaker16`, `rpgmaker` or `rpgmaker-xp`. See [Tile layouts](#tile-layouts). |
| `--variants <n>` | Generate `n` versions of every tile into the same sheet, side by side (`dual` and `blob` layouts). See [Variants](#variants). |
| `--count <n>` | Generate `n` sheets with consecutive seeds, written as `<output>_1.png`, `<output>_2.png`, ... |
| `--depth <8\|16>` | Bits per sample of the output. Default: the larger of the inputs'. |
| `--split` | Also write each tile to its own file, `<output>_<n>.png`, numbered by position in the sheet (left to right, then top to bottom). In the `dual` layout `n` is the corner mask. |
| `--preview <path>` | Also render a sample map that uses every tile. |
| `--mask` | Also write the blend weights as `<output>_mask.png`: 16-bit grey, white where the tiles are pure top texture. |
| `--map <name>[:<kind>]=<top>,<bottom>` | Blend another pair of maps the same way, into `<output>_<name>.png`. May be repeated. See [Other maps](#other-maps). |
| `--top-height <path>`, `--bottom-height <path>` | Height maps for [height blending](#height-blending). Default: the textures' brightness. |
| `--tiled <path.tsx>` | Write a [Tiled](#tiled) tile set with terrains. |
| `--godot <path.tres>` | Write a [Godot 4](#godot-4) TileSet with a terrain set. |
| `--gamemaker <path.txt>` | Write [GameMaker](#gamemaker) auto tile setup instructions (`gamemaker` and `gamemaker16` layouts). |
| `--gml <path.gml>` | Write a [GameMaker 1](#gamemaker-1-and-gamemaker-studio-1) script that places tiles from a `ds_grid` (`blob` and `gamemaker` layouts). |
| `--write-settings <path>` | Save the effective settings (defaults, settings file and options) to a file. |
| `-h`, `--help` | Show help. |
| `--version` | Show the version. |

Every setting below can also be given as an option, for example `--seam 0.4` or `--blend=6px`.
Options override the settings file.

The program exits with 0 on success, 1 on an error (for example, an unreadable image) and 2 on an
invalid command line.

### Settings

Lengths are fractions of the tile size, so the same settings work for any tile size. Add `px` to
give a length in pixels instead (`seam = 32px`). For non-square tiles, fractions apply to each axis.

| Key | Default | Description |
|---|---|---|
| `seam` | `0.5` | Where seams cross tile edges, measured from the top-texture corner. Below 0.5 shrinks the top-texture areas; above 0.5 grows them. |
| `blend` | `0.08` | Distance from the seam at which blending reaches the pure texture. `0` gives a hard edge. It is reduced, with a warning, if it does not fit between the seam and the tile corners. |
| `roughness` | `0.09` | Typical distance the seam wanders from a smooth line or arc. `0` gives clean geometric shapes. |
| `curve` | `walk` | `walk` for a jagged random walk, `wave` for smooth summed sine waves, `fractal` for layered noise with both large bends and fine detail. |
| `scale` | `0` | Size of the wiggles. For `walk`, the distance between random steps, with smooth curves in between (`0`: a step every sample). For `fractal`, the wavelength of the largest layer (`0`: a quarter tile). |
| `octaves` | `4` | Number of noise layers for `curve = fractal`, each half the size of the one before. |
| `waves` | `4` | Number of sine waves for `curve = wave`. More waves give more detail. |
| `samples` | `0` | Seam sample points across one tile; `0` uses one per pixel. Fewer samples give a coarser seam. |
| `diagonals` | `top` | Which texture stays connected through the two diagonal tiles (`top` or `bottom`). |
| `colorspace` | `linear` | `linear` mixes in linear light, which keeps brightness through transitions. `srgb` mixes stored values directly, as earlier versions did. |
| `height` | `0` | Strength of [height blending](#height-blending); `0` turns it off. Try `0.5`. |
| `dither` | `none` | `ordered` (an 8x8 Bayer pattern) or `noise` replace mixed colours in the blend zone with pixels of one texture or the other, for pixel art. |

A settings file has one `key = value` per line; text after `#` and lines without `=` are ignored.
`ct --write-settings settings.txt` writes a commented file with the defaults. See
[demo/settings.txt](demo/settings.txt).

Settings files from earlier versions still work. Their pixel-based keys are read as follows:

| Earlier key | Equivalent |
|---|---|
| `seamHeight = 64` | `seam = 64px` |
| `steepness = 10` | `blend = 10px` |
| `sampleCount = 129` | `samples = 129` |
| `variance = 5` | The same amount of wander as before, converted to `roughness` |

### Variants

Wherever the same corner pattern repeats, a single tile set repeats the same tile, which can show
on large areas. `--variants 4` generates four versions of every tile, with different seams but the
same edges, so any of them fits anywhere its pattern fits. They are placed side by side: variant
`v` of a tile is `v` sheet widths to the right of the first. The Tiled and Godot files include
every variant, and both editors then pick among them at random. `--preview` does the same.

### Height blending

With `height` above 0, the transition follows the textures' heights: where the top texture is
higher (taller grass blades), it reaches further into the bottom texture, and where the bottom
texture is higher (stones), the bottom texture shows through earlier. The heights are the
textures' brightness, or height maps given with `--top-height` and `--bottom-height` (the same
size as the textures). Pixels away from the transition are unchanged, so tiles still connect.

### Pixel art

For pixel art, use `--blend 0` for a hard edge between the textures, or keep a blend distance and
add `--dither ordered` (or `noise`) to turn the blend zone into a pattern of pixels from either
texture with no mixed colours. Ordered dithering lines up across tiles when the tile size is a
multiple of 8. A small `samples` value, such as `9`, gives a blockier seam.

### Other maps

`--map` blends extra maps, such as normal, roughness or height maps, with exactly the same seams
and weights as the textures, so the extra sheets line up with the colour sheet:

```
ct -t grass.png -b dirt.png -o terrain.png \
   --map normal=grass_n.png,dirt_n.png --map rough:data=grass_r.png,dirt_r.png
```

This writes `terrain_normal.png` and `terrain_rough.png`. The kind says how values are mixed:
`color` like the textures, `data` linearly with no colour-space conversion, and `normal` as normal
vectors that are renormalized after mixing. Without a kind, names containing `normal` are normal
maps and everything else is data. All maps must be the same size as the textures.

`--mask` writes the blend weights themselves, which shaders and other tools can use to mix
anything else the same way.

## Tile layouts

### `dual` (default): all 16 corner tiles

Each tile has a corner mask: add 1 if the top-left corner is top texture, 2 for top-right,
4 for bottom-left and 8 for bottom-right. The tile with mask `m` is at column `m % 4`, row `m / 4`:

```
 0  1  2  3        0: bottom texture only     15: top texture only
 4  5  6  7        3: top texture along the top edge
 8  9 10 11       12: top texture along the bottom edge
12 13 14 15     6, 9: diagonals
```

This is the complete set for corner-based autotiling, also called a "dual grid". Your map stores
one texture per grid point, and each tile is drawn between four grid points, using the tile whose
mask matches those four points. In engines, it corresponds to Godot's **Match Corners** terrain
mode and to a **Corner** Wang set in Tiled. `renderMap()` in [src/TileSet.h](src/TileSet.h) shows
how to pick tiles from a grid of corners.

### `blob`: the 47 blob tiles

Blob tiles store one texture per map cell, which is how most engines' autotiles work. Each top
cell is drawn with the tile that matches its eight neighbours; a corner neighbour only matters
when both edge neighbours next to it are also top texture, which leaves 47 different tiles. The
sheet holds them 8 per row in GameMaker's template order (see below), followed by a tile of plain
bottom texture. Tiles must have an even width and height.

### `gamemaker` and `gamemaker16`

Tile sets for GameMaker's auto tiles. `gamemaker` holds the 47 blob tiles in the order of the
47-tile template; `gamemaker16` holds the 16 corner tiles in the order of the 16-tile template.
Both leave the first cell empty, because GameMaker reserves tile 0 for "no tile". See
[GameMaker](#gamemaker) for setting them up.

### `rpgmaker` and `rpgmaker-xp`

Autotiles for RPG Maker, which builds every tile from quarters of a small block:

* `rpgmaker`: the 2x3 block of an **A2** floor autotile, for MV, MZ, VX and VX Ace. MV and MZ use
  48x48 tiles; VX and VX Ace use 32x32. Generate from textures of that size and paste the block
  into the A2 sheet at the autotile's position.
* `rpgmaker-xp`: the 3x4 autotile of RPG Maker XP, with 32x32 tiles. Save it in the project's
  `Graphics/Autotiles` folder.

The autotile is a patch of top texture on a background of bottom texture: paint the bottom
texture on the layer below. The blocks have no room for variants.

### `legacy`: the original 5x3 sheet

The layout produced by earlier versions: an island of top texture with its edges and outer corners
(left 3x3), its inner corners (right 2x2), and the bottom texture at row 3, column 4. It cannot
draw two diagonal corners meeting, so prefer `dual` for new projects.

## Using the tiles in engines and editors

The files below refer to the sheet by a path relative to themselves, so keep them in the same
place relative to the sheet, or write them next to it.

### GameMaker

```
ct -t grass.png -b dirt.png -o grass_tiles.png --layout gamemaker --gamemaker grass_tiles.txt
```

`grass_tiles.txt` holds the steps for the tile size used. In short: import the sheet as a sprite,
make a tile set from it with that tile size, and add an auto tile set using the 47-tile template
(or the 16-tile template for `--layout gamemaker16`). The tiles are already in template order, so
slot `n` is tile `n + 1`. The file also has the `"tiles"` and `"autoTileSets"` lines to paste
into the tile set's `.yy` file instead of assigning 47 tiles by hand, for GameMaker Studio 2.3 and
for GameMaker 2024 and later.

The auto tile paints the top texture. Put a tile layer or background of the plain bottom texture
underneath it. If the 16-tile brush paints the wrong texture in your version, swap `-t` and `-b`.

### GameMaker 1 and GameMaker Studio 1

These versions have no auto tiles, so `--gml` writes a script that places the tiles from a map
instead:

```
ct -t grass.png -b dirt.png -o grass_tiles.png --layout gamemaker --gml place_grass.gml
```

Import the sheet as a background (the script works out the tile positions itself, so no tile set
options are needed), and add the script as `place_grass`. Store your map in a `ds_grid`, with 0 for
bottom texture and anything else for top texture, and call:

```
place_grass(bg_grass_tiles, grid, 0, 0, 1000000);
```

The arguments are the background, the grid, the room position of cell (0, 0) and the tile depth.
It adds one tile with `tile_add` for every top cell. Draw the bottom texture underneath, for
example as the room's background. With `--layout blob`, the script also places the plain bottom
tile in the empty cells.

### Tiled

```
ct -t grass.png -b dirt.png -o grass_tiles.png --tiled grass_tiles.tsx
```

The `.tsx` file is a tile set with a Wang set, so the **Terrain Brush** paints the textures and
picks the right tiles automatically. Corner layouts (`dual`, `legacy`, `gamemaker16`) give a
Corner set with the two textures as terrains. Blob layouts give a Mixed set with the top texture
as its terrain; paint it over a layer of the plain bottom tile.

### Godot 4

```
ct -t grass.png -b dirt.png -o grass_tiles.png --godot grass_tiles.tres
```

Copy both files into your project and assign the `.tres` file as a TileMapLayer's tile set. It
has one terrain set: **Match Corners** for corner layouts, with both textures as terrains, or
**Match Corners and Sides** for blob layouts, with the top texture as its terrain. Paint with the
terrains in the TileMap editor's **Terrains** tab.

## Using it as a library

The tile generator is also a library, with a C API that works from C, C++ and other languages,
and a Python module built on it. It is installed with `cmake --install` and included in the
release archives.

### C and C++

The C API is in [src/connected_textures.h](src/connected_textures.h):

```c
#include <connected_textures.h>

ct_image top, bottom, sheet;
ct_load_image("grass.png", 0, 0, &top);
ct_load_image("dirt.png", 0, 0, &bottom);

ct_settings* settings = ct_settings_new();
ct_settings_set(settings, "roughness", "0.12");
ct_settings_set(settings, "blend", "6px");

ct_tileset* set = ct_generate(&top, &bottom, settings, "gamemaker", 1, 42);
if (!set)
    fprintf(stderr, "%s\n", ct_last_error());
ct_compose_sheet(set, 0, &sheet);
ct_save_png(&sheet, "grass_tiles.png");

ct_image_free(&sheet);
ct_tileset_free(set);
ct_settings_free(settings);
ct_image_free(&top);
ct_image_free(&bottom);
```

Settings take the same keys and values as settings files. Functions that can fail return 0 or
`NULL`, and `ct_last_error()` then describes the failure.

From CMake, after installing:

```cmake
find_package(connected_textures REQUIRED)
target_link_libraries(my_tool PRIVATE connected_textures::connected_textures)  # C API
# or connected_textures::core, the static C++ library behind it
```

Pass `-DCMAKE_PREFIX_PATH=/path/to/install` when configuring if it is not installed in a standard
location.

### Python

`connected_textures.py` (installed in `share/connected_textures/python`) uses ctypes, so nothing
needs compiling. It looks for the library in the `CT_LIBRARY` environment variable, next to
itself, and in the installation's `lib` or `bin` folder.

```python
import connected_textures as ct

top = ct.load_image("grass.png")
bottom = ct.load_image("dirt.png")
tiles = ct.generate(top, bottom, layout="dual", variants=2, seed=42, roughness=0.12, blend="6px")
tiles.sheet().save_png("grass_tiles.png")
tiles.sheet(ct.MASK_LAYER).save_png("grass_mask.png")
tiles.render_map(["....", ".XX.", ".X..", "...."]).save_png("map.png")
```

`Image.to_numpy()` and `Image.from_numpy()` convert to and from numpy arrays, if numpy is
installed.

## Limitations

* The input textures must be the same size, and should already tile seamlessly on their own.
* The output is always PNG.
* Blob tiles must have an even width and height.
* The GameMaker, RPG Maker, Tiled and Godot files follow those programs' documented formats.
  Please report any version where they do not load or paint correctly.

## Acknowledgments

* Uses [stb_image](https://github.com/nothings/stb) for reading images
* Uses [miniz](https://github.com/richgel999/miniz) for PNG compression
* The RPG Maker test checks the autotile layouts against the quarter table of RPG Maker MV's
  MIT-licensed `rpg_core.js`

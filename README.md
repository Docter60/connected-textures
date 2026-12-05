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

## How it works

Each tile is described by its four corners, each of which is either top or bottom texture. That
gives 16 combinations, and together those 16 tiles can draw any map. Wherever a tile edge runs
between a top corner and a bottom corner, the seam between the textures crosses that edge at a
fixed point (the `seam` setting, measured from the top corner). Because every tile sharing an edge
uses the same crossing point, neighbouring tiles always line up.

Inside each tile the seam wanders randomly. It is either a random walk that is pinned to end
exactly where it started (a Brownian bridge) or a sum of sine waves. The wandering fades to zero
near the edges the seam crosses, and the seam never comes within the blend distance of any other
tile edge. As a result, the pixels along every tile border are identical in all tiles, and the
seams cannot be seen. Each pixel's mix of the two textures depends on its distance to the seam,
and colours are mixed in linear light.

Generation is deterministic: the same seed and settings always produce the same tiles. The random
numbers do not depend on the compiler's standard library, so other platforms give the same seams,
apart from possible rounding differences in single pixels. The 16 tiles are generated in parallel.

## Building

Requires CMake 3.16 or newer and a C++17 compiler (GCC, Clang or MSVC). There are no other
dependencies; [stb_image](https://github.com/nothings/stb) is included in `third_party/`.

```
cmake -S . -B build
cmake --build build --config Release
```

The executable is `build/ct` (`build\Release\ct.exe` with Visual Studio).

To run the tests:

```
ctest --test-dir build --build-config Release --output-on-failure
```

Configure with `-DCT_SANITIZE=ON` to build with AddressSanitizer and UndefinedBehaviorSanitizer
(GCC and Clang).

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

| Option | Description |
|---|---|
| `-t`, `--top <path>` | Top texture (inside the connected area). Required. |
| `-b`, `--bottom <path>` | Bottom texture (outside it). Required; same size as the top texture. |
| `-o`, `--output <path>` | PNG file to write the tile sheet to. Required. |
| `-s`, `--settings <path>` | Settings file. Without it, `./settings.txt` is used if it exists. |
| `--seed <n>` | Random seed. The same seed and settings give the same tiles. |
| `--layout <dual\|legacy>` | Sheet arrangement (see [Tile layouts](#tile-layouts)). Default `dual`. |
| `--count <n>` | Generate `n` variants with consecutive seeds, written as `<output>_1.png`, `<output>_2.png`, ... |
| `--split` | Also write each tile to its own file, `<output>_<mask>.png` (mask `00` to `15`). |
| `--preview <path>` | Also render a sample map that uses every tile. |
| `--write-settings <path>` | Save the effective settings (defaults, settings file and options) to a file. |
| `-h`, `--help` | Show help. |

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
| `blend` | `0.08` | Distance from the seam at which blending reaches the pure texture. It is reduced, with a warning, if it does not fit between the seam and the tile corners. |
| `roughness` | `0.09` | Typical distance the seam wanders from a smooth line or arc. `0` gives clean geometric shapes. |
| `curve` | `walk` | `walk` for a jagged random walk, `wave` for smooth summed sine waves. |
| `waves` | `4` | Number of sine waves for `curve = wave`. More waves give more detail. |
| `samples` | `0` | Seam sample points across one tile; `0` uses one per pixel. Fewer samples give a coarser seam. |
| `diagonals` | `top` | Which texture stays connected through the two diagonal tiles (`top` or `bottom`). |
| `colorspace` | `linear` | `linear` mixes in linear light, which keeps brightness through transitions. `srgb` mixes stored values directly, as earlier versions did. |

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

## Tile layouts

### `dual` (default): all 16 tiles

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

### `legacy`: the original 5x3 sheet

The layout produced by earlier versions: an island of top texture with its edges and outer corners
(left 3x3), its inner corners (right 2x2), and the bottom texture at row 3, column 4. It cannot
draw two diagonal corners meeting, so prefer `dual` for new projects.

## Limitations

* The input textures must be the same size, and should already tile seamlessly on their own.
* Inputs can be any format stb_image reads (PNG, JPEG, BMP, TGA and more). 16-bit images are
  reduced to 8 bits. The output is always PNG.
* Tiles repeat exactly wherever the same corner pattern repeats. Generating a few variants with
  `--count` and mixing them in your map hides this.

## Acknowledgments

* Uses [stb_image](https://github.com/nothings/stb) and [stb_image_write](https://github.com/nothings/stb)

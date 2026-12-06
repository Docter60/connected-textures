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

* lay the tiles out for **GameMaker** (47-tile and 16-tile auto tiles, and scripts for GameMaker 1
  and 2), **Godot 4**, **Unity**, **LDtk**, **Tiled** and **RPG Maker** (MV, MZ, VX, VX Ace and
  XP), and write the files that set up automatic painting in them;
* blend up to eight terrains (water, sand, grass, rock...) in one set, or make path and river
  tiles;
* make variants of every tile, several seam crossings per edge, and patches of other terrains, to
  hide repetition;
* animate the seams (a tide) and the textures (flowing water);
* draw bands, shading and cliff walls along the seams, and let seams follow the textures' cracks;
* blend normal, height and other maps along exactly the same seams, and write the blend mask for
  runtime shaders (Godot, GameMaker and GLSL);
* blend by height, so that stones poke through grass, and make hard-edged, dithered or
  palette-limited pixel art;
* make isometric (diamond) tiles and hexagonal tiles;
* draw a level of your own with the tiles and save it for Godot, GameMaker (1 and 2), Tiled or
  LDtk, or as a ready-made Godot project or GameMaker package;
* write a normal map sheet for 2D lighting, and make textures that do not tile seamlessly do so;
* check a sheet after you paint over it, so that tiles still join;
* run in a web page where you paint a map with the tiles as they change, regenerate as you edit
  the inputs, or work through a batch into an atlas;
* be used as a library from C, C++ or Python, from Aseprite, or from a Godot editor plugin.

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

With more than two terrains, each corner holds one terrain, and every pair of neighbouring
terrains gets its own seam. Blob tiles (used by GameMaker and RPG Maker, see
[Tile layouts](#tile-layouts)) are drawn one per map cell instead of between four map points.
Each one is assembled from four half-size corner tiles, so they connect just as seamlessly.

Generation is deterministic: the same seed and settings always produce the same tiles. The random
numbers do not depend on the compiler's standard library, so other platforms give the same seams,
apart from possible rounding differences in single pixels. Tiles are generated in parallel.

## Getting it

Prebuilt programs for Linux, macOS and Windows are attached to each
[release](../../releases). Each archive holds the `ct` program, the library, its C header, the
CMake package and the Python module.

There is also a [web version](#web-version) that runs in the browser, and an
[Aseprite extension](#aseprite).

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
the new images, and commit them. With Python 3 installed, a test also checks the Unity and LDtk
rules by matching them on random maps the way those programs do.

### Packages

* **Python:** `pip install .` builds a wheel with the module, the library and the `ct` program
  (it needs CMake and a C++17 compiler; see [pyproject.toml](pyproject.toml)).
* **Homebrew** and **vcpkg:** [packaging/](packaging/) has a formula and an overlay port. Both
  need the release's tarball hash filled in before use, as their comments explain. With vcpkg:
  `vcpkg install connected-textures --overlay-ports=packaging/vcpkg`.

## Usage

```
ct -t <top-image> -b <bottom-image> -o <output.png> [options]
ct --terrain <image> --terrain <image> ... -o <output.png> [options]
```

For example, to generate the demo sheet and a preview map:

```
./build/ct -t demo/grass.png -b demo/dirt.png -o out.png --preview preview.png
```

The seed used is printed, so a result you like can be reproduced with `--seed`. To compare a few
results, use `--count 5`.

Inputs can be any format stb_image reads (PNG, JPEG, BMP, TGA and more), with 8 or 16 bits per
sample. The textures must be the same size, and should already tile seamlessly on their own (or
use `--tileable 0.15` to make them, by cross-fading their edges). If
they differ in channels or depth, the smaller one is converted. The output is PNG with the same
channels and depth as the inputs unless `--depth` says otherwise. Give `none` instead of a
texture for a transparent terrain, to draw tiles over another layer.

| Option | Description |
|---|---|
| `-t`, `--top <path>` | Top texture (inside the connected area). |
| `-b`, `--bottom <path>` | Bottom texture (outside it). |
| `--terrain <path>` | Instead of `-t` and `-b`: two to eight terrains, lowest first, each with its own `--terrain`. See [More terrains](#more-terrains). |
| `-o`, `--output <path>` | PNG file to write the tile sheet to. Required. |
| `-s`, `--settings <path>` | Settings file. Without it, `./settings.txt` is used if it exists. |
| `--seed <n>` | Random seed. The same seed and settings give the same tiles. |
| `--tile-seed <id>=<n>,...` | Seeds for single corner tiles. See [Rerolling single tiles](#rerolling-single-tiles). |
| `--layout <name>` | Sheet arrangement: `dual` (default), `blob`, `paths`, `gamemaker`, `gamemaker16`, `rpgmaker`, `rpgmaker-xp`, `legacy` or `hex`. See [Tile layouts](#tile-layouts). |
| `--variants <n>` | Generate `n` versions of every tile into the same sheet, side by side (`dual`, `blob` and `paths`). See [Variants](#variants). |
| `--count <n>` | Generate `n` sheets with consecutive seeds, written as `<output>_1.png`, `<output>_2.png`, ... |
| `--depth <8\|16>` | Bits per sample of the output. Default: the larger of the inputs'. |
| `--palette <path>`, `--colors <n>` | Snap the colours to a palette and write indexed PNGs. See [Pixel art](#pixel-art). |
| `--isometric`, `--iso-width <px>` | Make diamond tiles for isometric maps. See [Isometric tiles](#isometric-tiles). |
| `--split` | Also write each tile to its own file, `<output>_<n>.png`, numbered by position in the sheet (left to right, then top to bottom). |
| `--preview <path>` | Also render a sample map that uses every tile. |
| `--mask` | Also write the blend weights as `<output>_mask.png`. See [Other maps](#other-maps). |
| `--map <name>[:<kind>]=<top>,<bottom>` | Blend another pair of maps the same way, into `<output>_<name>.png`. May be repeated. See [Other maps](#other-maps). |
| `--top-height <path>`, `--bottom-height <path>` | Height maps for [height blending](#height-blending) and `follow`. Default: the textures' brightness. With `--terrain`, use `--heights <path>,<path>,...`. |
| `--edge-texture <path>`, `--cliff-texture <path>` | Textures for the band and the cliff walls. See [Decorations](#decorations). |
| `--tiled`, `--godot`, `--gamemaker`, `--gml`, `--gml1`, `--gdscript`, `--unity`, `--ldtk`, `--json` | Files for engines and editors. See [Using the tiles in engines and editors](#using-the-tiles-in-engines-and-editors). |
| `--godot-shader`, `--gm-shader`, `--glsl` | [Runtime shaders](#runtime-shaders). |
| `--level <map.txt>`, `--level-out <path>` | Draw a level of your own and save it for an engine. See [Levels](#levels). |
| `--gamemaker-package <path.yymps>`, `--godot-project <folder>` | A GameMaker package or a Godot project with the tiles and the level, ready to run. See [GameMaker](#gamemaker) and [Godot 4](#godot-4). |
| `--check <sheet.json>` | Check that the tiles of a sheet still join, for example after painting over them. See [Checking a sheet](#checking-a-sheet). |
| `--watch` | Keep running, and generate again whenever an input file or the settings file changes. |
| `--batch <manifest>`, `--atlas <path.png>` | Run many command lines, and pack the sheets into one atlas. See [Batches and atlases](#batches-and-atlases). |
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
| `crossings` | `1` | Points at which seams may cross each tile edge, 1 to 4 (`dual` layout). See [Variants](#variants). |
| `crossing-spread` | `0.1` | Distance of the outermost crossing points from `seam`. |
| `frames` | `1` | Animation frames. See [Animation](#animation). |
| `tide` | `0` | How far the seams move to and fro over the animation. |
| `flow` | | Texture movement over the animation, per terrain (lowest first), as `dx,dy` in texture sizes, for example `0,1 0,0`. |
| `framerate` | `8` | Animation frames per second, written into engine files. |
| `padding` | `0` | Pixels around every tile in the sheet, repeating its edges, against texture bleeding. The engine files account for it. |
| `tileable` | `0` | Makes textures that do not tile seamlessly do so, by cross-fading them in a band this wide at their edges (`0.15`, or `20px`). `0` leaves them as they are. |
| `normal-map` | `0` | Also writes a normal map sheet, `<output>_normal.png`, this strong (`1` is gentle). See [Normal maps](#normal-maps). |
| `edge-width`, `edge-offset`, `edge-softness`, `edge-color` | `0`, `0`, `0.5`, `#000000ff` | A band along the seams. See [Decorations](#decorations). |
| `shade-width`, `shade` | `0`, `0.5` | A shade on the lower terrain beside the seams. |
| `cliff`, `cliff-shade` | `0`, `0.5` | Cliff walls below raised terrain. |
| `follow` | `0` | How strongly seams follow the textures' cracks and gaps, 0 to 1 (corner layouts). See [Following the textures](#following-the-textures). |
| `patches`, `patch-size` | `0`, `0.3` | Patches of a neighbouring terrain in the plain tiles of every variant but the first. See [Variants](#variants). |

A settings file has one `key = value` per line; text after `#` and lines without `=` are ignored
(a `#` right after `=` starts a colour, as in `edge-color = #203040`).
`ct --write-settings settings.txt` writes a commented file with the defaults. See
[demo/settings.txt](demo/settings.txt).

Settings files from earlier versions still work. Their pixel-based keys are read as follows:

| Earlier key | Equivalent |
|---|---|
| `seamHeight = 64` | `seam = 64px` |
| `steepness = 10` | `blend = 10px` |
| `sampleCount = 129` | `samples = 129` |
| `variance = 5` | The same amount of wander as before, converted to `roughness` |

### More terrains

```
ct --terrain water.png --terrain sand.png --terrain grass.png -o coast.png
```

Terrains are given lowest first: each one is drawn over the ones before it. Corner layouts
(`dual`) then hold a tile for every combination of terrains at the four corners (81 tiles for
three terrains), so any terrain can meet any other. Blob and path layouts are layered: each
terrain above the lowest gets its own 47 (or 16) tiles over transparency, to be stacked in a tile
layer per terrain. The Tiled, Godot, GameMaker, Unity and LDtk files and the scripts all handle
more than two terrains, apart from the limits noted in their sections.

### Variants

Wherever the same corner pattern repeats, a single tile set repeats the same tile, which can show
on large areas. There are three ways to break that up:

* `--variants 4` generates four versions of every tile, with different seams but the same edges,
  so any of them fits anywhere its pattern fits. They are placed side by side: variant `v` of a
  tile is `v` blocks to the right of the first. The engine files include every variant, and
  editors pick among them at random. `--preview` does the same.
* `crossings = 3` lets each seam cross a tile edge at one of three points, so coastlines vary
  beyond what variants can do. Every tile then comes in a version for each combination of
  crossings on its edges (`dual` layout). The GDScript, GML and GML 1 scripts keep neighbouring
  tiles' crossings in step; Tiled, Godot, Unity and LDtk use the first crossing only.
* `patches = 2` scatters up to two patches of a neighbouring terrain over the plain tiles of every
  variant but the first: dirt showing through grass, tufts of grass on dirt.

### Rerolling single tiles

If one tile of an otherwise good sheet looks wrong, give it a seed of its own:

```
ct -t grass.png -b dirt.png -o tiles.png --seed 12 --tile-seed 6=1,9=44
```

The ids are those in the `--json` description (in the `dual` layout of two terrains, the corner
mask). A tile seed also keeps that tile as it is while `--seed` changes the others. Corner layouts
only.

### Animation

`frames = 8` makes eight frames of every tile, placed side by side like variants. Each frame is a
step through a loop, so the last leads back into the first:

* `tide = 0.05` moves the seams to and fro, like water lapping at a shore;
* `flow = "0,1 0,0"` moves the textures themselves: here the lowest terrain (water) flows down by
  one texture height per loop while the second stays still. Whole numbers loop seamlessly.

The Tiled, Godot and Unity files set the tiles up as animations at `framerate` frames per second.
For GameMaker, the frames are laid out for an animated tile set; LDtk has no animated tiles and
uses the first frame.

### Height blending

With `height` above 0, the transition follows the textures' heights: where the top texture is
higher (taller grass blades), it reaches further into the bottom texture, and where the bottom
texture is higher (stones), the bottom texture shows through earlier. The heights are the
textures' brightness, or height maps given with `--top-height` and `--bottom-height` (the same
size as the textures). Pixels away from the transition are unchanged, so tiles still connect.

### Following the textures

`follow = 0.7` bends each seam towards the low parts of the textures nearby, so a coastline runs
along the gaps between cobblestones instead of cutting through them. It uses the same heights as
height blending. The seams still cross the tile edges at the same points, so tiles connect as
before. Corner layouts only.

### Decorations

Bands, shading and cliffs are painted along the seams after blending (colour only, not other
maps):

* `edge-width = 0.04` with `edge-color = #3a2a1a` draws a band along every seam, such as a dark
  line of wet sand or a grassy lip. `edge-offset` moves it towards the lower terrain (positive) or
  the higher one (negative), `edge-softness` sets how softly it fades, and `--edge-texture` paints
  it with a texture instead of a colour.
* `shade-width = 0.1` darkens the lower terrain beside the seam, as if the higher terrain cast a
  shadow; `shade` sets how dark.
* `cliff = 0.15` draws a wall that drops from the higher terrain's edge onto the lower one, for
  raised plateaus. The wall is the higher terrain, darkened towards its foot by `cliff-shade`, or
  `--cliff-texture`.

They must fit within the tile edges like the blend, and the program says so if they do not.

### Pixel art

For pixel art, use `--blend 0` for a hard edge between the textures, or keep a blend distance and
add `--dither ordered` (or `noise`) to turn the blend zone into a pattern of pixels from either
texture with no mixed colours. Ordered dithering lines up across tiles when the tile size is a
multiple of 8. A small `samples` value, such as `9`, gives a blockier seam.

`--palette <path>` snaps every colour to a palette, compared in the OKLab colour space, and writes
the sheet, split tiles and preview as indexed PNGs. Palettes can be GIMP `.gpl`, `.hex` lists,
paint.net `.txt` files, or an image of the colours. `--colors 16` instead makes a 16-colour
palette from the sheet itself.

### Isometric tiles

`--isometric` turns the square tiles into 2:1 diamonds, as the ground looks on an isometric map:
the square's top-left corner becomes the diamond's top. The diamonds are as wide as the tiles
(rounded down to a multiple of 4) unless `--iso-width` says otherwise. The Tiled, Godot and JSON
files describe an isometric grid. Isometric sets need square textures and the `dual`, `legacy`,
`blob` or `paths` layout; the scripts, shaders, Unity and LDtk files are for square tiles.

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
maps and everything else is data. All maps must be the same size as the textures. With
`--terrain`, give a map per terrain, lowest first.

`--mask` writes the blend weights themselves: for two terrains, 16-bit grey, white where the
tiles are pure top texture; for up to five terrains, one channel per terrain above the lowest,
holding how much of it (or a higher one) covers each pixel. The [runtime shaders](#runtime-shaders)
draw with it.

### Normal maps

`--normal-map 1` also writes `<output>_normal.png`, a normal map sheet that lines up with the
tiles, for 2D lighting. It makes the higher terrain stand slightly above the lower one along the
seams and adds a little relief from the textures' brightness; larger values make both stronger.
The Godot tile set (`--godot`) then uses a CanvasTexture with the normal map, so `Light2D` nodes
light the tiles. For textures with normal maps of their own, use `--map normal=...` instead (see
above), which blends those.

### Levels

`--level` gives a level of your own, as a text file with a row of terrain digits per line (`0` or
`.` for the lowest terrain, `1` the next, and so on):

```
.........
..1111...
.111111..
..11.11..
.........
```

With corner layouts each digit is a map point, and the tiles lie between them; with blob, path
and hex layouts each digit is a cell. `--level-out` then saves the level drawn with the tiles,
by extension, and may be repeated:

| Extension | What it writes |
|---|---|
| `.tmx` | A Tiled map that uses the `--tiled` tile set. |
| `.tscn` | A Godot scene with a TileMapLayer that uses the `--godot` tile set. |
| `.gml` | A GameMaker function that places the level's tiles (`_gm1.gml`: a GameMaker 1 script). |
| `.png` | A picture of the level. |
| `.txt` | The level itself, tidied. |

`--ldtk`, `--gamemaker-package` and `--godot-project` include the level too (with hex tiles,
`--preview` draws it). [examples/island.txt](examples/island.txt) is a level to try.

### Checking a sheet

After you paint over tiles in an image editor, `ct --check tiles.json` (the description written
with `--json`) checks that every pair of tiles that can lie side by side still joins without a
visible step along their shared edge. It lists the pairs that do not and the tiles most to blame,
and exits with 1 if there are any. Corner, blob and path sheets can be checked; isometric, hex and
RPG Maker sheets cannot.

### Batches and atlases

`--batch tiles.txt` runs every command line in a manifest, one per line without the `ct`, with `#`
comments and paths relative to the manifest:

```
# tiles.txt
-t grass.png -b dirt.png -o out/grass.png --seed 4
--terrain water.png --terrain sand.png --terrain grass.png -o out/coast.png --layout blob
```

Add `--atlas out/atlas.png` to also pack every sheet into one image, with `out/atlas.json`
listing where each went. `--watch` works with batches too.

## Tile layouts

| Layout | Tiles | Variants | Frames | More terrains | Crossings |
|---|---|---|---|---|---|
| `dual` | corner | yes | yes | yes | yes |
| `blob` | blob | yes | yes | yes (layered) | |
| `paths` | path | yes | yes | yes (layered) | |
| `gamemaker` | blob | | yes | yes (layered) | |
| `gamemaker16` | corner | | yes | | |
| `rpgmaker`, `rpgmaker-xp` | blob | | | | |
| `legacy` | corner | | | | |
| `hex` | hexagon | yes | | yes (layered) | |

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
how to pick tiles from a grid of corners. With more terrains, the corners' terrains are the digits
of the tile's number (top-left lowest), and `--json` lists every tile's corners.

### `blob`: the 47 blob tiles

Blob tiles store one texture per map cell, which is how most engines' autotiles work. Each top
cell is drawn with the tile that matches its eight neighbours; a corner neighbour only matters
when both edge neighbours next to it are also top texture, which leaves 47 different tiles. The
sheet holds them 8 per row in GameMaker's template order (see below), followed by a tile of plain
bottom texture. Tiles must have an even width and height.

### `paths`: roads and rivers

Path tiles join only the neighbours beside them, not those on a diagonal, which suits roads,
rivers and fences: 16 tiles, after a tile of plain bottom texture. They are blob tiles with side
neighbours only, so they work with the same engine files (Godot's **Match Sides** mode, a Tiled
**Edge** set). Tiles must have an even width and height.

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

### `hex`: hexagonal tiles

Pointy-top hexagons, one per map cell, with every odd row moved half a tile to the right
(Godot's stacked hexagon layout). A tile's terrain reaches its sides where the neighbour on that
side has the same terrain or a higher one, and stops short where it is lower, so each terrain
above the lowest needs 64 tiles, one for each combination of the six sides. The sheet holds the
plain lowest terrain first, then the 64 tiles in rows of 8: the tile whose open sides add up to
`m` is at column `m % 8` of the `m / 8`th row, counting 1 for the east side, 2 south-east, 4
south-west, 8 west, 16 north-west and 32 north-east. With three or more terrains, each terrain's
tiles lie over transparency, to be stacked in layers like blob tiles.

The tiles are as wide as the textures (an even width) and about 1.15 times as high, rounded to a
multiple of 4. The textures are laid on the hexagons' grid, which shears them slightly, so every
tile matches its neighbours wherever it lies. Hex sets come with `--preview`, `--godot` (a
TileSet whose terrain set matches sides), `--json` and `--level-out` (`.txt` and `.png`), and take
the `blend`, `roughness`, `padding`, `tileable` and `variants` settings.

## Using the tiles in engines and editors

The files below refer to the sheet by a path relative to themselves, so keep them in the same
place relative to the sheet, or write them next to it. Each can be combined with the others in
one run.

### GameMaker

```
ct -t grass.png -b dirt.png -o grass_tiles.png --layout gamemaker --gamemaker grass_tiles.txt
```

`grass_tiles.txt` holds the steps for the tile size used. In short: import the sheet as a sprite,
make a tile set from it with that tile size, and add an auto tile set using the 47-tile template
(or the 16-tile template for `--layout gamemaker16`). The tiles are already in template order, so
slot `n` is tile `n + 1`. The file also has the `"tiles"` and `"autoTileSets"` lines to paste
into the tile set's `.yy` file instead of assigning 47 tiles by hand, for GameMaker Studio 2.3 and
for GameMaker 2024 and later. With more terrains, there is an auto tile per terrain.

The auto tile paints the top texture. Put a tile layer or background of the plain bottom texture
underneath it. If the 16-tile brush paints the wrong texture in your version, swap `-t` and `-b`.

To skip the steps, `--gamemaker-package terrain.yymps` writes a local package for GameMaker 2.3 or
later with the sprite, the tile set (with its auto tiles filled in), the `--gml` functions and an
object that draws the level (`--level`, or the preview's map) when the game runs. Choose
**Tools > Import Local Package**, import everything, and put the object in a room.

For maps made in code, `--gml` writes GameMaker Studio 2.3+ functions that fill a tile map from a
`ds_grid` of terrain numbers:

```
ct -t grass.png -b dirt.png -o grass_tiles.png --layout gamemaker --gml grass_tiles.gml
```

```gml
grass_tiles_place(layer_tilemap_get_id("Tiles"), grid);
grass_tiles_place(layer_tilemap_get_id("Tiles"), grid, 2, seed);  // blob, paths: terrain, seed
grass_tiles_place(layer_tilemap_get_id("Tiles"), grid, seed);     // corner layouts: seed
```

With blob and path layouts each grid cell is a map cell; the optional terrain argument places a
layered set's terrain on its own layer. With corner layouts each grid cell is a map point and tile
`(i, j)` is drawn between points `(i, j)` to `(i + 1, j + 1)`, so place the tile layer half a tile
up and left. The functions pick variants and crossings so that neighbouring tiles match; the
seed changes which. The file's comments describe each function.

### GameMaker 1 and GameMaker Studio 1

These versions have no auto tiles, so `--gml1` writes a script that places the tiles from a map
instead:

```
ct -t grass.png -b dirt.png -o grass_tiles.png --layout gamemaker --gml1 place_grass.gml
```

Import the sheet as a background (the script works out the tile positions itself, so no tile set
options are needed), and add the script as `place_grass`. Store your map in a `ds_grid`, with 0 for
bottom texture and higher numbers for the terrains above, and call:

```
place_grass(bg_grass_tiles, grid, 0, 0, 1000000);
```

The arguments are the background, the grid, the room position of cell (0, 0) and the tile depth.
It adds one tile with `tile_add` for every top cell. Draw the bottom texture underneath, for
example as the room's background. With `--layout blob`, the script also places the plain bottom
tile in the empty cells. With corner layouts, the grid holds map points, as for `--gml`. GameMaker 1
scripts place still tiles, and blob and path tiles of two terrains.

### Godot 4

```
ct -t grass.png -b dirt.png -o grass_tiles.png --godot grass_tiles.tres
```

Copy both files into your project and assign the `.tres` file as a TileMapLayer's tile set. It
has one terrain set: **Match Corners** for corner layouts, with every texture as a terrain,
**Match Corners and Sides** for blob layouts, or **Match Sides** for paths, with each texture
drawn over the one below as a terrain. Paint with the terrains in the TileMap editor's
**Terrains** tab.

Godot's own terrain painting only looks at the cells being painted, which suits blob tiles but
not a true dual grid. For corner layouts, `--gdscript grass_tiles.gd` writes a script for a
second TileMapLayer: paint the terrains with their plain tiles on a "world" layer, and the
scripted layer, set half a tile up and left, draws the connected tiles between them and redraws
whenever the world layer changes, in the editor and in the game. It keeps crossings and variants
consistent, which Godot's terrains cannot.

`--godot-project <folder>` writes a whole Godot 4.3+ project: the sheet, its tile set and a main
scene with the level (`--level`, or the preview's map), ready to open and run. With `--godot`,
`--level-out level.tscn` writes just the scene. Hex sets give a hexagon TileSet in the stacked
layout, offset along the horizontal axis.

#### Editor plugin

[packaging/godot](packaging/godot/) holds an editor plugin: a dock that makes sheets and tile
sets from textures in your project with the `ct` program, and makes them again whenever Godot
imports a changed texture, so you can paint a texture and see the tiles update. Copy
`addons/connected_textures` into your project (or build the zip with
`cmake --build build --target godot_addon`) and turn it on in the project settings; see its
[README](packaging/godot/README.md).

#### Sample projects

`cmake --build build --target examples` writes `build/examples/godot`, a Godot project with a
level and the plugin set up, and `build/examples/gamemaker/terrain.yymps`; see
[examples/README.md](examples/README.md).

### Unity

```
ct -t grass.png -b dirt.png -o grass_tiles.png --layout blob --unity
```

Needs the **2D Tilemap Extras** package. `--unity` writes, next to the sheet:

* `grass_tiles.png.meta`: import settings that slice the sheet into a sprite per tile (point
  filtering, no compression, one tile per unit);
* `grass_tiles_<terrain>.asset` (and `.meta`): a **Rule Tile** per terrain.

Copy them all into the same folder under `Assets`, then paint with the rule tiles:

* **Blob and path layouts:** paint each cell with its terrain's rule tile, on one tile map. With
  more terrains (layered), use a tile map per terrain, stacked in order, and paint each terrain on
  its own tile map wherever the terrain is that one or higher. The `gamemaker` layout has no
  plain bottom tile, so put the bottom terrain on a tile map below.
* **Corner layouts** (two terrains): set the tile map's **Tile Anchor** to (1, 0, 0) and paint
  every cell with one of the two rule tiles. Each cell then draws the tile of its bottom-right
  corner, a dual grid.

Variants become random sprites, and frames an animation. The ids in the files come from the
names, so give different sheets different names.

### LDtk

```
ct -t grass.png -b dirt.png -o grass_tiles.png --ldtk grass.ldtk
```

The `.ldtk` file is a project with the sheet as a tile set and an IntGrid layer whose auto-layer
rules paint it: value 1 is the lowest terrain, 2 the next, and so on. Open it in LDtk 1.5 or
later and paint the values. Corner layouts work with any number of terrains: each cell draws the
tile of its bottom-right corner, half a tile down and right, so the half tile along the level's
top and left edges stays empty (outside the level counts as more of the cell's own terrain). Blob
and path layouts need two terrains. Variants are picked at random; LDtk has no animated tiles, so
only the first frame is used. To add the rules to an existing project, copy the layer and tile set
across in LDtk.

### Tiled

```
ct -t grass.png -b dirt.png -o grass_tiles.png --tiled grass_tiles.tsx
```

The `.tsx` file is a tile set with a Wang set, so the **Terrain Brush** paints the textures and
picks the right tiles automatically. Corner layouts (`dual`, `legacy`, `gamemaker16`) give a
Corner set with the textures as terrains. Blob layouts give a Mixed set, and paths an Edge set,
with each texture above the lowest as a terrain; paint it over a layer of the plain bottom tile.
With `--level`, `--level-out level.tmx` writes a map of the level that uses the tile set.

### Your own engine

`--json tiles.json` describes the sheet: tile size, layout, padding, and for every tile its
position, id, variant and frame, plus its corner terrains and edge crossings (corner tiles) or
its terrain and neighbour mask (blob and path tiles, and hex tiles, whose mask counts the six
sides as described under [`hex`](#hex-hexagonal-tiles)).

### Runtime shaders

Instead of baking the textures into the tiles, a shader can mix them while the game runs, using
the mask sheet as the tiles. The textures can then be any size, animated or swapped at runtime:

```
ct -t grass.png -b dirt.png -o tiles.png --godot tiles.tres --godot-shader terrain.gdshader
ct -t grass.png -b dirt.png -o tiles.png --gm-shader shd_terrain
ct -t grass.png -b dirt.png -o tiles.png --glsl terrain.frag
```

Each writes the mask sheet too (`tiles_mask.png`). For Godot, `--godot` with `--godot-shader`
also writes `tiles_mask.tres`, a tile set for the mask sheet: give the TileMapLayer that tile set
and a ShaderMaterial with the shader, and set the terrain textures on it. For GameMaker,
`--gm-shader shd_terrain` writes the shader's `.vsh` and `.fsh` and `shd_terrain_setup.gml`, whose
`shd_terrain_set(sprites)` starts drawing a tile map (made from the mask sheet) with the terrain
sprites. The GLSL 3.30 shader is for your own engine; its comments list what it needs. Shaders
handle up to five terrains (corner tiles, or blob and path tiles of two terrains), and square
tiles.

### Aseprite

`cmake --build build --target aseprite_extension` packs
`build/connected-textures.aseprite-extension`. Install it with **Edit > Preferences > Extensions
> Add Extension**, open the top and bottom textures as two sprites, and choose **File > Export >
Connected Textures...**. It runs the `ct` program (give its path if it is not on your `PATH`),
with any of the options above, and opens the sheet.

## Web version

[web/](web/) is a page that does most of this in the browser, with nothing uploaded: add or drop
textures (or pick a sample set), choose the layout, a style and settings, and the tiles update as
you change them.

* **Map:** paint terrains onto a map drawn with the tiles, with brushes of several sizes;
  right-drag paints the lowest terrain and Alt+click picks a terrain. **Random**, **Clear** and
  **Sample** start a new map, and **Play** runs the animation.
* **Tile sheet:** pointing at a tile shows what it is. Click a corner tile for a new version of
  it, Shift+click to keep it when the seed changes, and Alt+click to reset it.
* The view zooms with the mouse wheel, the − and + buttons or keys, around the pointer; drag it
  (or hold Space) to move, and **1:1** or **Fit** (or 0 and F, or a double-click) show the image
  at its actual size or whole.
* **Undo** and **Redo** (Ctrl+Z, Ctrl+Shift+Z) cover settings and painting, and **Link** copies a
  link that holds the settings, the map and, for sample sets, the textures.
* It saves the sheet, mask, normal map, every engine file and the level for each engine, or
  **Download everything** as one zip with a folder per engine. It remembers your settings and
  map for the next visit, and once loaded it works offline and can be installed as an app.

Tiles are made in a background worker, so the page stays responsive; it runs on a single thread,
so large tiles take longer than with `ct`. Hexagonal tiles are only in `ct` for now. To build it,
with [Emscripten](https://emscripten.org):

```
emcmake cmake -S . -B build-web
cmake --build build-web
python3 -m http.server -d build-web/web
```

and open `http://localhost:8000`. The page needs to be served, not opened as a file.

[.github/workflows/pages.yml](.github/workflows/pages.yml) builds the page and publishes it with
GitHub Pages on every push to the main branch. To turn it on, choose **GitHub Actions** as the
source under the repository's **Settings > Pages**.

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

`connected_textures.py` (installed in `share/connected_textures/python`, or with `pip install .`)
uses ctypes, so nothing needs compiling. It looks for the library in the `CT_LIBRARY` environment
variable, next to itself, and in the installation's `lib` or `bin` folder.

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
* Blob and path tiles must have an even width and height.
* Hexagonal tiles are pointy-top in the stacked layout only, with no animation, crossings,
  decorations or engine files other than Godot's; the textures are sheared slightly to fit the
  hexagons' grid.
* The GameMaker, Godot, Unity, LDtk, Tiled and RPG Maker files, the packages, projects and
  plugin, and the scripts and shaders follow those programs' documented formats, and the Unity
  and LDtk rules are checked by simulation, but not every version has been tried. Please report
  any version where they do not load or paint correctly.

## Acknowledgments

* Uses [stb_image](https://github.com/nothings/stb) for reading images
* Uses [miniz](https://github.com/richgel999/miniz) for PNG compression
* The RPG Maker test checks the autotile layouts against the quarter table of RPG Maker MV's
  MIT-licensed `rpg_core.js`

"""Tests for the Python bindings. Run by CTest with CT_LIBRARY pointing at the built library."""

import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import connected_textures as ct  # noqa: E402


def solid(width, height, color, depth=8):
    pixel = bytes(color) if depth == 8 else b"".join(v.to_bytes(2, sys.byteorder) for v in color)
    return ct.Image(width, height, len(color), depth, pixel * (width * height))


def expect_error(function):
    try:
        function()
    except ct.ConnectedTexturesError as error:
        assert str(error), "errors carry a message"
        return
    raise AssertionError("expected ConnectedTexturesError")


def main():
    assert ct.version().count(".") == 2

    top, bottom = solid(32, 32, [255, 255, 255]), solid(32, 32, [0, 0, 0, 255])
    tiles = ct.generate(top, bottom, seed=3, roughness=0.12, blend="4px", curve="fractal")
    assert tiles.tile_ids == list(range(16))
    sheet = tiles.sheet()
    assert (sheet.width, sheet.height, sheet.channels, sheet.depth) == (128, 128, 4, 8)
    assert tiles.tile(15).data == solid(32, 32, [255, 255, 255, 255]).data
    mask = tiles.sheet(ct.MASK_LAYER)
    assert (mask.channels, mask.depth) == (1, 16)

    # The same seed gives the same tiles
    again = ct.generate(top, bottom, seed=3, roughness=0.12, blend="4px", curve="fractal")
    assert again.sheet().data == sheet.data

    blob = ct.generate(top, bottom, layout="gamemaker", seed=1)
    assert len(blob.tile_ids) == 48
    assert blob.sheet().width == 8 * 32
    preview = blob.render_map(["....", ".XX.", ".X..", "...."])
    assert (preview.width, preview.height) == (128, 128)

    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "sheet.png")
        sheet.save_png(path)
        loaded = ct.load_image(path)
        assert loaded.data == sheet.data

    # Three terrains, crossings and a transparent terrain
    grey = solid(32, 32, [128, 128, 128])
    three = ct.generate_terrains([bottom, grey, top], seed=4, crossings=2, crossing_spread=0.08)
    assert len(three.tile_ids) > 81
    layered = ct.generate_terrains([None, grey, top], layout="gamemaker", seed=4)
    assert len(layered.tile_ids) == 47 * 2 + 1 and layered.sheet().channels == 4

    expect_error(lambda: ct.generate(top, bottom, layout="hexagons"))
    expect_error(lambda: ct.generate(top, bottom, seam=2))
    expect_error(lambda: ct.generate(top, solid(16, 16, [0, 0, 0])))
    expect_error(lambda: ct.load_image("does-not-exist.png"))
    print("python bindings: all tests passed")


if __name__ == "__main__":
    main()

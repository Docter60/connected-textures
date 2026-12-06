"""Python bindings for the connected textures library.

A thin ctypes wrapper around the C API in the shared library (libconnected_textures.so,
connected_textures.dll or libconnected_textures.dylib), so nothing needs compiling.

    import connected_textures as ct

    top = ct.load_image("grass.png")
    bottom = ct.load_image("dirt.png")
    tiles = ct.generate(top, bottom, layout="dual", seed=42, roughness=0.12, blend="6px")
    tiles.sheet().save_png("terrain.png")

The library is looked for in the CT_LIBRARY environment variable (a full path), next to this
file, in an installation's lib folder, and finally on the system's library path.
"""

import ctypes
import ctypes.util
import os
import sys

__all__ = ["ConnectedTexturesError", "Image", "TileSet", "version", "load_image", "generate", "generate_terrains",
           "MASK_LAYER"]

MASK_LAYER = -1


class ConnectedTexturesError(Exception):
    """Raised when the library reports a failure"""


class _CImage(ctypes.Structure):
    _fields_ = [
        ("width", ctypes.c_int),
        ("height", ctypes.c_int),
        ("channels", ctypes.c_int),
        ("depth", ctypes.c_int),
        ("pixels", ctypes.c_void_p),
    ]


def _library_names():
    if sys.platform == "win32":
        return ["connected_textures.dll"]
    if sys.platform == "darwin":
        return ["libconnected_textures.dylib"]
    return ["libconnected_textures.so"]


def _load_library():
    candidates = []
    if os.environ.get("CT_LIBRARY"):
        candidates.append(os.environ["CT_LIBRARY"])
    here = os.path.dirname(os.path.abspath(__file__))
    for folder in (here, os.path.join(here, "..", "..", "..", "lib"), os.path.join(here, "..", "..", "..", "bin")):
        candidates += [os.path.join(folder, name) for name in _library_names()]
    found = ctypes.util.find_library("connected_textures")
    if found:
        candidates.append(found)
    for path in candidates:
        if os.path.isfile(path) or path == found:
            try:
                return ctypes.CDLL(path)
            except OSError:
                continue
    raise ConnectedTexturesError(
        "Could not find the connected_textures shared library; set CT_LIBRARY to its path")


_lib = _load_library()

_image_p = ctypes.POINTER(_CImage)
_signatures = {
    "ct_version": (ctypes.c_char_p, []),
    "ct_last_error": (ctypes.c_char_p, []),
    "ct_settings_new": (ctypes.c_void_p, []),
    "ct_settings_free": (None, [ctypes.c_void_p]),
    "ct_settings_set": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]),
    "ct_settings_load": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_char_p]),
    "ct_load_image": (ctypes.c_int, [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, _image_p]),
    "ct_save_png": (ctypes.c_int, [_image_p, ctypes.c_char_p]),
    "ct_image_free": (None, [_image_p]),
    "ct_generate": (ctypes.c_void_p,
                    [_image_p, _image_p, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_uint64]),
    "ct_generate_terrains": (ctypes.c_void_p, [ctypes.POINTER(_image_p), ctypes.c_int, ctypes.c_void_p, ctypes.c_char_p,
                                               ctypes.c_int, ctypes.c_uint64]),
    "ct_tileset_free": (None, [ctypes.c_void_p]),
    "ct_compose_sheet": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_int, _image_p]),
    "ct_render_map": (ctypes.c_int, [ctypes.c_void_p, ctypes.POINTER(ctypes.c_char_p), ctypes.c_int, _image_p]),
    "ct_tile_count": (ctypes.c_int, [ctypes.c_void_p]),
    "ct_tile_id": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_int]),
    "ct_tile_image": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, _image_p]),
}
for _name, (_restype, _argtypes) in _signatures.items():
    _function = getattr(_lib, _name)
    _function.restype = _restype
    _function.argtypes = _argtypes


def _check(result):
    if not result:
        raise ConnectedTexturesError(_lib.ct_last_error().decode("utf-8", "replace"))
    return result


def _path(path):
    return os.fsencode(os.fspath(path))


def version():
    """The library version, such as "1.0.0" """
    return _lib.ct_version().decode()


class Image:
    """An image: interleaved channels (1-4) of 8 or 16 bits per sample, rows tightly packed.

    `data` holds the samples as bytes; 16-bit samples are native-endian.
    """

    def __init__(self, width, height, channels, depth=8, data=None):
        if depth not in (8, 16) or not 1 <= channels <= 4:
            raise ValueError("images need 1 to 4 channels and a depth of 8 or 16")
        size = width * height * channels * depth // 8
        self.width, self.height, self.channels, self.depth = width, height, channels, depth
        self.data = bytes(size) if data is None else bytes(data)
        if len(self.data) != size:
            raise ValueError("expected %d bytes of pixel data, got %d" % (size, len(self.data)))

    def __repr__(self):
        return "Image(%dx%d, %d channels, %d-bit)" % (self.width, self.height, self.channels, self.depth)

    @classmethod
    def _take(cls, c_image):
        """Copies an image returned by the library and releases the library's copy"""
        try:
            size = c_image.width * c_image.height * c_image.channels * c_image.depth // 8
            data = ctypes.string_at(c_image.pixels, size)
            return cls(c_image.width, c_image.height, c_image.channels, c_image.depth, data)
        finally:
            _lib.ct_image_free(ctypes.byref(c_image))

    def _c_image(self):
        buffer = (ctypes.c_ubyte * len(self.data)).from_buffer_copy(self.data)
        c_image = _CImage(self.width, self.height, self.channels, self.depth, ctypes.cast(buffer, ctypes.c_void_p))
        c_image._buffer = buffer  # keep the pixels alive as long as the struct
        return c_image

    def save_png(self, path):
        _check(_lib.ct_save_png(ctypes.byref(self._c_image()), _path(path)))

    def to_numpy(self):
        """The pixels as a numpy array of shape (height, width, channels)"""
        import numpy
        dtype = numpy.uint8 if self.depth == 8 else numpy.uint16
        return numpy.frombuffer(self.data, dtype=dtype).reshape(self.height, self.width, self.channels).copy()

    @classmethod
    def from_numpy(cls, array):
        """An image from a uint8 or uint16 array of shape (height, width) or (height, width, channels)"""
        import numpy
        array = numpy.ascontiguousarray(array)
        if array.dtype not in (numpy.uint8, numpy.uint16):
            raise ValueError("arrays must be uint8 or uint16")
        if array.ndim == 2:
            array = array[:, :, None]
        height, width, channels = array.shape
        return cls(width, height, channels, 8 if array.dtype == numpy.uint8 else 16,
                   array.astype(array.dtype.newbyteorder("=")).tobytes())


def load_image(path, channels=0, depth=0):
    """Loads an image file; channels and depth of 0 keep the file's own"""
    c_image = _CImage()
    _check(_lib.ct_load_image(_path(path), channels, depth, ctypes.byref(c_image)))
    return Image._take(c_image)


class TileSet:
    """A generated tile set; see generate()"""

    def __init__(self, handle, layout, variants):
        self._handle = handle
        self.layout = layout
        self.variants = variants

    def __del__(self):
        if getattr(self, "_handle", None):
            _lib.ct_tileset_free(self._handle)
            self._handle = None

    @property
    def tile_ids(self):
        """The ids of the tiles in each variant: corner masks, or blob neighbour masks"""
        return [_lib.ct_tile_id(self._handle, i) for i in range(_lib.ct_tile_count(self._handle))]

    def sheet(self, layer=0):
        """The sheet in the tile set's layout; layer MASK_LAYER gives the blend weights"""
        c_image = _CImage()
        _check(_lib.ct_compose_sheet(self._handle, layer, ctypes.byref(c_image)))
        return Image._take(c_image)

    def tile(self, tile_id, variant=0, layer=0):
        c_image = _CImage()
        _check(_lib.ct_tile_image(self._handle, tile_id, variant, layer, ctypes.byref(c_image)))
        return Image._take(c_image)

    def render_map(self, rows):
        """Renders a map from strings where 'X' marks top texture (see the README)"""
        encoded = [row.encode() for row in rows]
        array = (ctypes.c_char_p * len(encoded))(*encoded)
        c_image = _CImage()
        _check(_lib.ct_render_map(self._handle, array, len(encoded), ctypes.byref(c_image)))
        return Image._take(c_image)


def generate(top, bottom, layout="dual", variants=1, seed=0, settings_file=None, **settings):
    """Generates a tile set from two textures (Image objects of the same size).

    Settings are given by their keys, as in settings files: generate(top, bottom, seam=0.4,
    blend="6px", curve="fractal"). Keys with hyphens take underscores: crossing_spread=0.1. A
    settings file is applied first if given. bottom may be None for a transparent terrain.
    """
    return generate_terrains([bottom, top], layout, variants, seed, settings_file, **settings)


def generate_terrains(terrains, layout="dual", variants=1, seed=0, settings_file=None, **settings):
    """Generates a tile set from two to eight terrains, lowest first (None = transparent)"""
    handle = _check(_lib.ct_settings_new())
    try:
        if settings_file is not None:
            _check(_lib.ct_settings_load(handle, _path(settings_file)))
        for key, value in settings.items():
            _check(_lib.ct_settings_set(handle, key.replace("_", "-").encode(), str(value).encode()))
        c_images = [None if t is None else t._c_image() for t in terrains]
        array = (_image_p * len(terrains))(*[ctypes.pointer(c) if c is not None else _image_p() for c in c_images])
        tile_set = _lib.ct_generate_terrains(array, len(terrains), handle, layout.encode(), variants, seed)
        return TileSet(_check(tile_set), layout, variants)
    finally:
        _lib.ct_settings_free(handle)

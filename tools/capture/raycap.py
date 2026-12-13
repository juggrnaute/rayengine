"""RayEngine - read the training-data capture's files (.raycap) into NumPy arrays.

The format (src/capture/CaptureFile.h): b"RAYCAP1\\n", the header's length (4 bytes, little-endian),
the header as JSON, then each image's bytes in the header's order, each compressed with zstd
("compression": "zstd") or stored as they are ("none").

    import raycap
    frame = raycap.read("capture/inputs_00000.raycap")
    frame.header["time"], frame.header["eye"]
    light = frame.image("noisy_diffuse")          # float32, height x width x 4
    frame.names()                                  # every image's name

Needs NumPy, and the zstandard package for compressed files (pip install numpy zstandard).
Docs: docs/capture.md.
"""

import json
import struct

import numpy as np

MAGIC = b"RAYCAP1\n"

# nvrhi's format names -> (NumPy type, channels). Half floats come back as float32.
FORMATS = {
    "RGBA16_FLOAT": (np.float16, 4),
    "RGB16_FLOAT": (np.float16, 3),
    "RG16_FLOAT": (np.float16, 2),
    "R16_FLOAT": (np.float16, 1),
    "RGBA32_FLOAT": (np.float32, 4),
    "RG32_FLOAT": (np.float32, 2),
    "R32_FLOAT": (np.float32, 1),
    "RGBA8_UNORM": (np.uint8, 4),
    "RGBA32_UINT": (np.uint32, 4),
    "R32_UINT": (np.uint32, 1),
    "R11G11B10_FLOAT": (None, 1),
    "RGB10A2_UNORM": (None, 1),
}


class Frame:
    def __init__(self, header, raw):
        self.header = header
        self._raw = raw  # name -> bytes, as the GPU held them

    def names(self):
        return [entry["name"] for entry in self.header["images"]]

    def entry(self, name):
        for entry in self.header["images"]:
            if entry["name"] == name:
                return entry
        raise KeyError(name)

    def image(self, name):
        """The image as height x width x channels; float32 for float formats, packed formats as uint32."""
        entry = self.entry(name)
        data = self._raw[name]
        kind, channels = FORMATS.get(entry["format"], (None, 1))
        if kind is None:
            # (A packed format: each texel's bits, to be unpacked by whoever needs it.)
            kind = {4: np.uint32, 8: np.uint64, 2: np.uint16, 1: np.uint8}[entry["bytesPerTexel"]]
            channels = 1
        array = np.frombuffer(data, dtype=kind).reshape(entry["height"], entry["width"], channels)
        return array.astype(np.float32) if kind in (np.float16, np.float32) else array


def read(path, images=None):
    """A .raycap file; `images`: the names to load (None: all)."""
    with open(path, "rb") as f:
        if f.read(len(MAGIC)) != MAGIC:
            raise ValueError(f"{path}: not a .raycap file")
        (length,) = struct.unpack("<I", f.read(4))
        header = json.loads(f.read(length).decode("utf-8"))
        if header.get("version") != 1:
            raise ValueError(f"{path}: version {header.get('version')}, this reader knows 1")
        compressed = header.get("compression") == "zstd"
        decompressor = None
        if compressed:
            import zstandard  # (pip install zstandard)
            decompressor = zstandard.ZstdDecompressor()
        raw = {}
        for entry in header["images"]:
            stored = f.read(entry["storedBytes"])
            if len(stored) != entry["storedBytes"]:
                raise ValueError(f"{path}: cut short in {entry['name']}")
            if images is not None and entry["name"] not in images:
                continue
            data = decompressor.decompress(stored, max_output_size=entry["bytes"]) if compressed else stored
            if len(data) != entry["bytes"]:
                raise ValueError(f"{path}: {entry['name']} is the wrong size")
            raw[entry["name"]] = data
    return Frame(header, raw)

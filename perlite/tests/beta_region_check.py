"""Extract seed-42 Beta block IDs from a trusted local save. Arguments are world folder and output path."""
import sys
import zlib
from pathlib import Path


def blocks(region, x, z):
    with (region / f"r.{x >> 5}.{z >> 5}.mcr").open("rb") as source:
        source.seek(((x & 31) + (z & 31) * 32) * 4)
        source.seek(int.from_bytes(source.read(3), "big") * 4096)
        size = int.from_bytes(source.read(4), "big")
        if source.read(1) != b"\x02" or not 1 < size <= 255 * 4096:
            raise ValueError(f"Missing or unsupported chunk {x}, {z}")
        data = zlib.decompress(source.read(size - 1))
        tag = b"\x07\x00\x06Blocks\x00\x00\x80\x00"
        start = data.index(tag) + len(tag)
        if b"TerrainPopulated\x01" not in data or start + 32768 > len(data):
            raise ValueError(f"Incomplete chunk {x}, {z}")
        return data[start:start + 32768]


if __name__ == "__main__":
    world, output = map(Path, sys.argv[1:])
    with output.open("xb") as dest:
        for cx in range(-5, 5):
            for cz in range(-5, 5):
                dest.write(blocks(world / "region", cx, cz))

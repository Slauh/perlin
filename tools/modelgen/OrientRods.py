"""Expand a legacy PBM1 north-facing end rod into all six placements."""
import json
from pathlib import Path
import struct
from merge_inventory_models import unpack, pack

DIRECTIONS = ((0,-1,0), (0,1,0), (0,0,-1), (0,0,1), (-1,0,0), (1,0,0))
QUAD = struct.Struct("<BBbbBBH20f")


def rotate(data, face):
    # Proper quarter turns around the centre preserve winding and the UVs on each vertex.
    def turn(x, y, z):
        return ((x,z,-y), (x,-z,y), (x,y,z), (-x,y,-z), (z,y,-x), (-z,y,x))[face]
    out = bytearray()
    for quad in QUAD.iter_unpack(data):
        q = list(quad)
        for j in range(3):
            if q[j] >= 0:
                q[j] = DIRECTIONS.index(turn(*DIRECTIONS[q[j]]))
        for j in range(7, 19, 3):
            q[j:j+3] = [x + 0.5 for x in turn(*(x - 0.5 for x in q[j:j+3]))]
        out.extend(QUAD.pack(*q))
    return bytes(out)


def update(folder):
    path = folder / "block_models.bin"
    tex, variants, entries, states, items = unpack(path.read_bytes())
    ids = dict(struct.iter_unpack("<iI", states))
    rods = {props["facing_direction"][1]: h for h, name, props, *_ in
            json.loads((folder / "block_states.json").read_text()) if name == "minecraft:end_rod"}
    if sorted(rods) != list(range(6)):
        raise ValueError("Expected six end rod states")
    unique = {ids[h] for h in rods.values()}
    if len(unique) == 6:
        return
    if len(unique) != 1:
        raise ValueError("Mixed end rod models")
    flags, groups = entries[ids[rods[3]]]
    for encoded, h in rods.items():
        face = encoded if encoded < 2 else encoded ^ 1
        if face == 2:
            continue
        rotated = []
        for group in groups:
            choices = []
            for variant, weight in group:
                choices.append((len(variants), weight))
                variants.append(rotate(variants[variant], face))
            rotated.append(choices)
        ids[h] = len(entries)
        entries.append((flags, rotated))
    states = b"".join(struct.pack("<iI", h, entry) for h, entry in ids.items())
    path.write_bytes(pack(tex, variants, entries, states, items))


if __name__ == "__main__":
    update(Path(__file__).resolve().parents[2] / "resources/data/blocks")

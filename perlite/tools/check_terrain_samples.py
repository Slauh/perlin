"""Compare generated End stone occupancy and Nether biome IDs with recorded BDS samples."""
import json
from pathlib import Path
import subprocess
import sys

fixtures = Path(__file__).resolve().parents[1] / "tests" / "fixtures"
biomes = ["hell", "soulsand_valley", "crimson_forest", "warped_forest", "basalt_deltas"]


def check(probe):
    jobs = []
    for path in sorted(fixtures.rglob("*the_end*full.json")):
        jobs.append(("E", json.loads(path.read_text())))
    for path in sorted(fixtures.glob("*nether_biome_samples.json")):
        jobs.extend(("N", chunk) for chunk in json.loads(path.read_text())["chunks"])
    request = "".join(f"{kind} {data['seed']} {data['chunk'][0]} {data['chunk'][1]}\n"
                      for kind, data in jobs)
    rows = subprocess.check_output([probe], input=request, text=True).splitlines()
    if not jobs or len(rows) != len(jobs):
        raise RuntimeError("Missing terrain probe output")
    totals = {"E": 0, "N": 0}
    errors = 0
    for (kind, data), row in zip(jobs, rows):
        if len(row) != (32768 if kind == "E" else 256):
            raise RuntimeError("Invalid sample count")
        differences = 0
        if kind == "E":
            palette = data.get("permutation_palette")
            for x, z, runs in data["columns"]:
                for low, high, block in runs:
                    name = palette[block][0] if palette else block
                    base = (x % 16 * 16 + z % 16) * 128
                    for y in range(low, min(high + 1, 128)):
                        differences += (name == "minecraft:end_stone") != (row[base + y] == "1")
                        totals[kind] += 1
        else:
            for x, _, z, name in data["samples"]:
                observed = biomes[int(row[x % 16 * 16 + z % 16])]
                differences += name != "minecraft:" + observed
                totals[kind] += 1
        if differences:
            print(kind, data["seed"], data["chunk"], differences, "differences")
            errors += differences
    print(totals["E"], "End stone checks,", totals["N"], "Nether biome checks,", errors, "differences")
    return int(errors != 0 or not all(totals.values()))


if __name__ == "__main__":
    sys.exit(check(sys.argv[1]))

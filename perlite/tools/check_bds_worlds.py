#!/usr/bin/env python3
"""Compare complete, structured Perlite chunks against captured BDS permutations."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from compare_bds_columns import load_actual, load_reference


def check(args, source, output):
    expected_states, states = {}, {}
    case, expected = load_reference(source, expected_states)
    dimension = case["dimension"]
    x, z = case["chunk"]
    if case["column_step"] != 1 or not case["structures_enabled"] or not expected_states:
        raise ValueError(f"Incomplete fixture {source}")
    mode = "--block-states" if args.raw else "--script-states"
    with output.open("w") as stream:
        subprocess.run([args.program, args.data, str(case["seed"]), str(x), str(z),
                        "structured", "1", dimension, mode], stdout=stream, check=True)
    actual = load_actual(output, states)
    if expected.keys() != actual.keys() or expected.keys() != states.keys():
        raise ValueError(f"Position or state coverage mismatch for {source}")
    ids = sum(expected[p] != actual[p] for p in expected)
    props = sum(expected[p] == actual[p] and expected_states[p] != states[p] for p in expected)
    print(dimension, case["seed"], x, z, len(expected), ids, props, flush=True)
    return len(expected), ids, props


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path, help="bedrock_reference_columns executable")
    parser.add_argument("data", type=Path, help="Perlin resources/data directory")
    parser.add_argument("--raw", action="store_true", help="use network palette properties")
    parser.add_argument("--fixtures", type=Path, default=Path(__file__).resolve().parents[1]
                        / "tests/fixtures/bds_1.26.71.1")
    args = parser.parse_args()
    sources = sorted(args.fixtures.glob("*.json"))
    if not sources:
        parser.error("No fixtures found")
    print("dimension seed x z positions id_errors state_only_errors")
    with tempfile.TemporaryDirectory() as tmp:
        rows = [check(args, source, Path(tmp) / "actual.txt") for source in sources]
    total, ids, props = map(sum, zip(*rows))
    print("Total", total, ids, props)
    return int(ids + props != 0)


if __name__ == "__main__":
    raise SystemExit(main())

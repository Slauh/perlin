"""Compare generated block IDs with a local Beta 1.7.3 client JAR.

Run with Python 3, a JDK and a GCC/Clang C++23 compiler on PATH.
The test runs the supplied JAR's generation code. Only use a trusted copy.
Overworld uses ordered decoration before scheduled ticks. Nether tests
ordered origins and the live halo replay against the same x-major sweep.
--live also compares the full JAR world loader and fails on any difference.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jar", type=Path)
    parser.add_argument("--seeds", nargs="+", type=int, default=[42, 0, -123456, 123456789, 8675309])
    parser.add_argument("--live", action="store_true")
    args = parser.parse_args()
    jar = args.jar.resolve(strict=True)
    root = Path(__file__).resolve().parents[1]
    native = root / "src/world/level/levelgen/beta"
    reference = root / "tests/reference/beta"
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)

        def run(*command):
            subprocess.run(command, cwd=work, check=True)

        run("javac", "-cp", jar, "-d", work, reference / "fd.java", reference / "Nether.java")
        for test, adapter, flags in (("population", "fd", []), ("nether", "Nether", ["features"])):
            program = work / (test + (".exe" if os.name == "nt" else ""))
            run(os.environ.get("CXX", "g++"), "-std=c++23", "-O2", "-ffp-contract=off",
                "-I", root / "src", root / f"tests/beta_{test}_test.cpp",
                *(native / f"Beta{part}.cpp" for part in ("Noise", "Caves", "Terrain")),
                "-o", program)
            for seed in args.seeds:
                print(f"{test} seed {seed}", flush=True)
                output = work / "reference.bin"
                run("java", f"-Dbeta.seed={seed}", "-cp", os.pathsep.join(map(str, (work, jar))),
                    adapter, output, *flags)
                run(program, output, str(seed), *flags)
                output.unlink()
        if args.live:
            classes = work / "live"
            classes.mkdir()
            run("javac", "-cp", jar, "-d", classes, reference / "Live.java")
            program = work / ("region.exe" if os.name == "nt" else "region")
            run(os.environ.get("CXX", "g++"), "-std=c++23", "-O2", "-ffp-contract=off",
                "-I", root / "src", root / "tests/beta_region_check.cpp",
                *(native / f"Beta{part}.cpp" for part in ("Noise", "Caves", "Terrain")),
                "-o", program)
            failed = []
            for seed in args.seeds:
                print(f"live world seed {seed}", flush=True)
                output = work / "live.bin"
                run("java", "-Xmx512m", "-cp", os.pathsep.join(map(str, (classes, jar))),
                    "Live", str(seed), output)
                result = subprocess.run([program, output, "--fresh", str(seed), str(seed)], cwd=work)
                if result.returncode:
                    failed.append(seed)
            if failed:
                raise SystemExit(f"Live world differences for seeds {failed}")


if __name__ == "__main__":
    main()

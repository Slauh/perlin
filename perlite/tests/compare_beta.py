"""Compare generated block IDs with a local Beta 1.7.3 client JAR.

Run with Python 3, a JDK and a GCC/Clang C++23 compiler on PATH.
The test runs the supplied JAR's generation code. Only use a trusted copy.
Overworld uses ordered decoration before scheduled ticks. Nether tests
each decoration origin against four adjacent undecorated terrain columns.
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


if __name__ == "__main__":
    main()

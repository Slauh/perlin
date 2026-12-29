"""Keep Ninja incremental across clean Actions checkouts and tar restores."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

from retry_configure import remove_tree

BUILD = Path("build")
STATE = BUILD / ".fast-times.json"
REQUIRED = ("CMakeCache.txt", "build.ninja", ".ninja_deps", ".ninja_log")


def files(root):
    for base, dirs, names in os.walk(root):
        dirs[:] = [d for d in dirs if d != ".git"]
        for name in names:
            path = Path(base, name)
            if path != STATE and not path.is_symlink():
                yield path


def inputs():
    tracked = subprocess.check_output(["git", "ls-files", "-z"]).decode().split("\0")
    for name in tracked:
        if name:
            path = Path(name)
            if path.is_file() and not path.is_symlink():
                yield path
    for root in (".cpm-cache", "fast-sdk"):
        yield from files(root)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def save():
    # Objects and generated files are restored together. Only external inputs
    # need content checks. Preserve NTFS precision lost in tar archives.
    # The commit stamp changes on each push. Always relink the client from
    # cached objects instead of transferring the old executable twice.
    (BUILD / "Perlin.exe").unlink(missing_ok=True)
    state = {
        "outputs": {str(p): p.stat().st_mtime_ns for p in files(BUILD)},
        "inputs": {str(p): [digest(p), p.stat().st_mtime_ns] for p in inputs()},
    }
    STATE.write_text(json.dumps(state), encoding="utf-8")


def set_time(path, stamp):
    if path.stat().st_mtime_ns != stamp:
        os.utime(path, ns=(stamp, stamp))


def restore():
    if not STATE.exists() or not all((BUILD / f).is_file() for f in REQUIRED):
        raise ValueError("missing build metadata")
    state = json.loads(STATE.read_text(encoding="utf-8"))
    # Iterate local files, never use a cached filename as a write destination.
    for path in files(BUILD):
        set_time(path, state["outputs"][str(path)])
    old = state["inputs"]
    now = time.time_ns()
    if max(state["outputs"].values()) >= now:
        raise ValueError("build cache timestamps are in the future")
    # Ninja already sees modified or missing dependencies. New headers with
    # existing names can change include resolution without changing a source.
    previous_names = {Path(name).name.lower() for name in (*old, *state["outputs"])}
    same = changed = 0
    for path in inputs():
        record = old.pop(str(path), None)
        if record and record[0] == digest(path):
            set_time(path, record[1])
            same += 1
        else:
            # A new header can shadow an include without appearing in the
            # previous dependency graph. Recheck compilation in that case.
            if not record and is_header(path) and path.name.lower() in previous_names:
                raise ValueError(f"new include: {path}")
            set_time(path, now)
            changed += 1
    print(f"Restored Ninja state: {same} unchanged inputs, {changed} changed, {len(old)} removed")


def is_header(path):
    return path.suffix.lower() in {".h", ".hh", ".hpp", ".hxx", ".inc", ".inl", ".ipp", ".tpp"}


def prepare():
    if BUILD.exists():
        try:
            restore()
        except (OSError, ValueError, KeyError, TypeError, OverflowError) as error:
            print(f"::warning::Starting a clean build: {error}")
            remove_tree(BUILD)


if __name__ == "__main__":
    {"restore": prepare, "save": save}[sys.argv[1]]()

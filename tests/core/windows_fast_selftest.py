"""Check that the automatic and manual fast build stays out of all publishing lanes."""
import fnmatch
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/ci"))
import windows_fast_cache as cache

WORKFLOW = (ROOT / ".github/workflows/build.yml").read_text()
JOB, REST = WORKFLOW.split("\n  windows-fast:\n", 1)[1].split("\n  publication:\n", 1)


class FastWindows(unittest.TestCase):
    def test_push_scope(self):
        self.assertIn("  push:\n    branches: ['**']", WORKFLOW)
        self.assertIn("github.event_name == 'push' && !github.event.deleted", JOB)
        self.assertNotIn("needs:", JOB)
        self.assertNotIn("cancel-in-progress: true", JOB)
        self.assertIn("github.ref == 'refs/heads/main' && !github.event.deleted", REST.split("steps:", 1)[0])

    def test_release_excludes_development_artifact(self):
        name = re.search(r"upload-artifact@v\d+\s+with:\s+name: (\S+)", JOB)[1]
        release = REST.split("- name: Download packages", 1)[1]
        pattern = re.search(r'pattern: "([^"]+)"', release)[1]
        self.assertFalse(fnmatch.fnmatchcase(name, pattern))
        self.assertTrue(fnmatch.fnmatchcase("Perlin-windows-x64.zip", pattern))

    def test_isolated_dispatch(self):
        self.assertIn("github.event_name == 'workflow_dispatch' && inputs['windows-fast']", JOB)
        self.assertIn("!inputs['windows-fast']", REST.split("steps:", 1)[0])
        self.assertIn("contents: read", JOB)
        self.assertNotIn("write", JOB)
        self.assertNotIn("gh release", JOB)
        self.assertNotIn("windows-fast", REST.split("\n  native:", 1)[1])

    def test_incremental_cache(self):
        self.assertIn("path: build\n          key: ${{ steps.toolchain.outputs.prefix }}${{ github.sha }}", JOB)
        self.assertIn("restore-keys: |\n            ${{ steps.toolchain.outputs.prefix }}", JOB)
        self.assertLess(JOB.index("windows_fast_cache.py restore"), JOB.index("cmake -B build"))
        self.assertLess(JOB.index("windows_boot_smoke.py"), JOB.index("windows_fast_cache.py save"))

    def test_package(self):
        self.assertIn("--target Perlin", JOB)
        for option in ("LTO", "LIBAV", "SPIRV_OPT", "BUILD_TESTS"):
            self.assertIn(f"-DPERLIN_{option}=OFF", JOB)
        for dll in ("libcrypto*.dll", "libssl*.dll", "Microsoft.VC*.CRT/*.dll"):
            self.assertIn(dll, JOB)
        self.assertIn('install(FILES "${_sdl}/lib/x64/SDL3.dll"', (ROOT / "cmake/PerlinDependencies.cmake").read_text())
        self.assertLess(JOB.index("windows_boot_smoke.py"), JOB.index("upload-artifact"))
        self.assertIn("name: Perlin-windows-x64\n          path: dist/", JOB)


class IncrementalBuild(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.addCleanup(os.chdir, pathlib.Path.cwd())
        os.chdir(temporary.name)
        subprocess.run(["git", "init", "-q"], check=True)
        self.source = pathlib.Path("client.cpp")
        self.header = pathlib.Path("client.hpp")
        self.obj = pathlib.Path("build/client.obj")
        self.sdk = pathlib.Path("fast-sdk/include/ssl.h")
        self.dep = pathlib.Path(".cpm-cache/pkg/version/lib.h")
        self.before = 1700000000123456700
        self.after = self.before + 3000000000
        for p in (self.source, self.header, self.sdk, self.dep):
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text("a")
            os.utime(p, ns=(self.before, self.before))
        subprocess.run(["git", "add", "client.cpp", "client.hpp"], check=True)
        self.obj.parent.mkdir()
        for name in (*cache.REQUIRED, "client.obj", "Perlin.exe"):
            p = self.obj.parent / name
            p.write_text("data")
            os.utime(p, ns=(self.after, self.after))
        cache.save()
        # Simulate a new checkout and loss of subsecond archive timestamps.
        for p in (self.source, self.header, self.sdk, self.dep, self.obj):
            p.touch()

    def test_unchanged_inputs(self):
        cache.prepare()
        for path in (self.source, self.header, self.sdk, self.dep):
            self.assertEqual(path.stat().st_mtime_ns, self.before)
        self.assertEqual(self.obj.stat().st_mtime_ns, self.after)
        self.assertFalse(pathlib.Path("build/Perlin.exe").exists())

    def test_changed_inputs_even_with_old_timestamp_and_same_size(self):
        for path in (self.source, self.header, self.sdk):
            path.write_text("b")
            os.utime(path, ns=(self.before, self.before))
        cache.prepare()
        for path in (self.source, self.header, self.sdk):
            self.assertGreater(path.stat().st_mtime_ns, self.obj.stat().st_mtime_ns)
        self.assertLess(self.dep.stat().st_mtime_ns, self.obj.stat().st_mtime_ns)

    def test_missing_dependency_log(self):
        pathlib.Path("build/.ninja_deps").unlink()
        cache.prepare()
        self.assertFalse(self.obj.exists())

    def test_shadowing_header(self):
        pathlib.Path("lib.h").write_text("new")
        subprocess.run(["git", "add", "lib.h"], check=True)
        cache.prepare()
        self.assertFalse(self.obj.exists())

    def test_new_source_keeps_objects(self):
        pathlib.Path("new.cpp").write_text("new")
        subprocess.run(["git", "add", "new.cpp"], check=True)
        cache.prepare()
        self.assertTrue(self.obj.exists())

    def test_corrupt_manifest(self):
        cache.STATE.write_text("{")
        cache.prepare()
        self.assertFalse(self.obj.exists())


if __name__ == "__main__":
    unittest.main()

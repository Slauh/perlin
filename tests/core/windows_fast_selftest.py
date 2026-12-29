"""Check that a fast dispatch stays out of all publishing lanes."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
WORKFLOW = (ROOT / ".github/workflows/build.yml").read_text()
JOB, REST = WORKFLOW.split("\n  windows-fast:\n", 1)[1].split("\n  publication:\n", 1)


class FastWindows(unittest.TestCase):
    def test_isolated_dispatch(self):
        self.assertIn("github.event_name == 'workflow_dispatch' && inputs['windows-fast']", JOB)
        self.assertIn("!inputs['windows-fast']", REST.split("steps:", 1)[0])
        self.assertIn("contents: read", JOB)
        self.assertNotIn("write", JOB)
        self.assertNotIn("gh release", JOB)
        self.assertNotIn("windows-fast", REST.split("\n  native:", 1)[1])

    def test_package(self):
        self.assertIn("--target Perlin", JOB)
        for option in ("LTO", "LIBAV", "SPIRV_OPT", "BUILD_TESTS"):
            self.assertIn(f"-DPERLIN_{option}=OFF", JOB)
        for dll in ("libcrypto*.dll", "libssl*.dll", "Microsoft.VC*.CRT/*.dll"):
            self.assertIn(dll, JOB)
        self.assertIn('install(FILES "${_sdl}/lib/x64/SDL3.dll"', (ROOT / "cmake/PerlinDependencies.cmake").read_text())
        self.assertLess(JOB.index("windows_boot_smoke.py"), JOB.index("upload-artifact"))
        self.assertIn("name: Perlin-windows-x64\n          path: dist/", JOB)


if __name__ == "__main__":
    unittest.main()

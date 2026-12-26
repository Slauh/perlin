"""Tests for the scene runner's strict report checks. No game frames are generated."""
import unittest
from run_scene_tests import validate_native96


class Native96(unittest.TestCase):
    def test_validation(self):
        row = dict(status="ok", requested_distance=96, render_distance=96, min_effective_distance=96,
                   min_granted_distance=96, render_scale=1, min_scale=1, max_scale=1, frame_generation=1,
                   generated_frames=0, max_fps=0, vsync=False, meshed_at_start=1, renderer="Vulkan")
        validate_native96(row)
        for key, value in dict(status="lost focus", requested_distance=64, render_distance=48,
                               min_effective_distance=95, min_granted_distance=80, render_scale=.75,
                               min_scale=.8, max_scale=1.1, generated_frames=1, frame_generation=2,
                               vsync=True, max_fps=600, meshed_at_start=0, renderer="none").items():
            with self.subTest(key=key), self.assertRaises(ValueError):
                validate_native96(dict(row, **{key: value}))


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
import sys
from pathlib import Path
import unittest
import copy
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/mods'))
from validate_mod_catalog import validate
from renderer_benchmark import rank, backend_matches, moving_run_error


class Features(unittest.TestCase):
    def test_catalog(self):
        entry = dict(id='example.tools', version='1.0', name='Tools', description='General tools',
                     api_revision=4, bytes=4096, sha256='a'*64,
                     url='https://github.com/example/tools/releases/download/v1.0/tools.zip')
        doc = {'schema': 1, 'mods': [entry]}
        self.assertEqual(validate(doc), 1)
        for key, value in [('url','https://github.com/example/tools/releases/latest/download/tools.zip'),
                           ('url','https://github.com/example/tools/releases/download/../tools.zip'),
                           ('url','https://github.com@other.com/example/tools/releases/download/v1/tools.zip'),
                           ('sha256','abc'), ('bytes',True), ('api_revision',0), ('id','../bad')]:
            bad = copy.deepcopy(doc); bad['mods'][0][key] = value
            with self.assertRaises(ValueError): validate(bad)
        with self.assertRaises(ValueError): validate({'schema':1,'mods':[entry,entry]})

    def test_moving_terrain(self):
        t = dict(samples=500, non_replay_frames=500, replayed_terrain_frames=0, camera_moved_frames=499,
                 min_granted_distance=32, min_effective_distance=32, resolution_changes=0, unfocused_frames=0,
                 shader_not_ready_frames=0, min_scale=1, max_scale=1)
        report = dict(telemetry=t, resolution=[1920, 1080], render_scale=1, vsync=False, max_fps=0,
                      frame_generation=1, generated_frames=0)
        self.assertIsNone(moving_run_error(report, 32, None))
        self.assertTrue(moving_run_error(report, 32, [1280, 720]))
        for key, value in [('replayed_terrain_frames', 1), ('non_replay_frames', 490), ('min_scale', .75),
                           ('camera_moved_frames', 2), ('min_granted_distance', 12), ('unfocused_frames', 1)]:
            self.assertTrue(moving_run_error(dict(report, telemetry={**t, key: value}), 32, None))

    def test_ranking(self):
        def report(backend, low, p99, avg):
            return {'renderer':backend, 'slowest_1_percent_fps':low, 'frame_ms':{'p99':p99},
                    'average_fps':avg,'frames':1000}
        self.assertTrue(backend_matches('d3d12','Direct3D 12'))
        self.assertFalse(backend_matches('vulkan','OpenGL ES'))
        result = rank({'d3d12':[report('Direct3D 12',55,19,70)]*2,
                       'vulkan':[report('Vulkan',45,25,100)]*2,
                       'gles':[report('Vulkan',200,5,200)]*2,
                       'metal':[report('Metal',60,10,100)]}, 2)
        self.assertEqual([r['renderer'] for r in result], ['d3d12','vulkan'])


if __name__ == '__main__': unittest.main()

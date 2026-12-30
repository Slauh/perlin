"""Group local bastion templates by the pool IDs used in their connectors."""
import json
import sys
from pathlib import Path


def pool(path):
    folder, name = path.rsplit('/', 1)
    if '__' in name:
        group, name = name.split('__')
        folder += '/' + group
    if folder.startswith('units/stages') or folder == 'units/fillers':
        return folder + '/' + name[:7]
    if folder.endswith('_stables'):
        return folder + '/' + name.split('_')[0]
    if folder == 'units/walls':
        return folder + '/wall_bases'
    if folder == 'units/wall_units' and name.startswith('edge'):
        return 'units/edge_wall_units'
    if folder == 'hoglin_stable/starting_pieces' and name.endswith('_mirrored'):
        return 'hoglin_stable/mirrored_starting_pieces'
    if path == 'hoglin_stable/walls/wall_base':
        return 'hoglin_stable/wall_bases'
    if folder == 'treasure/extensions':
        if name.startswith('house'):
            return folder + '/houses'
        return folder + ('/small_pool' if name.startswith('small') else '/large_pool')
    return folder


if __name__ == '__main__':
    root = Path(sys.argv[1]) / 'structures/bastion'
    for file in sorted(root.rglob('*.nbt')):
        path = file.relative_to(root).with_suffix('').as_posix()
        if '/' in path:
            print('    {' + json.dumps(pool(path)) + ', ' + json.dumps(path) + '},')

"""Index village pieces from a merged local behavior pack."""
from pathlib import Path
import json
import sys

root = Path(sys.argv[1]) / 'structures' / 'village'
for style in ('plains', 'desert', 'savanna', 'snowy', 'taiga'):
    for kind in ('streets', 'houses', 'terminators'):
        for file in sorted((root / style / kind).glob('*.nbt')):
            key = file.relative_to(root / style).with_suffix('').as_posix()
            print('    {' + json.dumps(style) + ', ' + json.dumps(key) + '},')

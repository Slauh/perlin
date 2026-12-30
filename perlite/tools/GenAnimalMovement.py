"""Export per-species goals from a merged vanilla behavior pack."""
import json
import sys
from pathlib import Path


def movement(folder):
    for path in sorted((folder / 'entities').glob('*.json')):
        entity = json.loads(path.read_text(encoding='utf-8')).get('minecraft:entity', {})
        if 'description' not in entity:
            continue
        groups = [entity.get('components', {}), *entity.get('component_groups', {}).values()]
        def behavior(key):
            full = 'minecraft:behavior.' + key
            return next((group[full] for group in groups if full in group), {})
        food = behavior('tempt')
        parent = behavior('follow_parent')
        mate = behavior('breed')
        if food or parent or mate:
            yield (entity['description']['identifier'], food.get('within_radius', 10),
                   food.get('speed_multiplier', 1), parent.get('speed_multiplier', 1),
                   mate.get('speed_multiplier', 1))


if __name__ == '__main__':
    for row in sorted(movement(Path(sys.argv[1]))):
        print('            {' + ', '.join(map(json.dumps, row)) + '},')

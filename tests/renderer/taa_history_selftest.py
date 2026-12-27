"""Reference check for TAA neighborhood reduction (not native shader execution)."""
from pathlib import Path
import math
import random

shader = (Path(__file__).resolve().parents[2] / 'src/shaders/slang/programs/taa.slang').read_text()
assert 'bool history = u_taa.y > 0.5;' in shader
assert 'float centreDepth = history ? fetchDepth(base) : 0.0;' in shader
assert 'float nearest = centreDepth;' in shader
assert 'if (x != 0 || y != 0)' in shader
assert shader.index('if (!ok)') < shader.index('vec3 mean = m1 / 9.0;')


def reduce_neighborhood(colors, depths, offset, history, optimized):
    reads = 0
    nearest = 0.0
    index = 4  # center wins equal-depth ties
    if history or not optimized:
        nearest = depths[index]
        reads += 1
    sums = [0.0] * 3
    m1 = [0.0] * 3
    m2 = [0.0] * 3
    wsum = 0.0
    for i, color in enumerate(colors):
        x, y = i % 3 - 1, i // 3 - 1
        w = math.exp(-1.6 * ((x - offset[0]) ** 2 + (y - offset[1]) ** 2))
        for c in range(3):
            sums[c] += color[c] * w
            if history or not optimized:
                m1[c] += color[c]
                m2[c] += color[c] * color[c]
        wsum += w
        if not optimized or (history and i != 4):
            reads += 1
            if depths[i] > nearest:
                nearest, index = depths[i], i
    resolved = tuple(c / max(wsum, 0.0001) for c in sums)
    if not history or nearest <= 0.0000001:
        return (resolved,), reads
    return (resolved, nearest, index, tuple(m1), tuple(m2)), reads


rng = random.Random(48902)
old_reads = new_reads = 0
for _ in range(20000):
    colors = [tuple(rng.random() for _ in range(3)) for _ in range(9)]
    depths = [rng.randrange(5) / 4.0 for _ in range(9)]
    offset = (rng.random() - 0.5, rng.random() - 0.5)
    history = bool(rng.randrange(2))
    old, a = reduce_neighborhood(colors, depths, offset, history, False)
    new, b = reduce_neighborhood(colors, depths, offset, history, True)
    assert old == new
    assert a == 10 and b == (9 if history else 0)
    old_reads += a
    new_reads += b
print(f'20000 modeled TAA neighborhoods: {old_reads} -> {new_reads} depth samples (mixed history validity)')


# A gather centered at (x / width, y / height) covers the four texels
# straddling this grid intersection. Retain the source coordinates so a
# channel permutation cannot accidentally pass on a flat depth buffer.
programs = Path(__file__).resolve().parents[2] / 'src/shaders/slang/programs'
post = (programs / 'post.slang').read_text()
hiz = (programs / 'hiz_build.slang').read_text()
assert shader.count('s_depth.GatherRed') == 4 and post.count('s_depth.GatherRed') == 2
assert 'float3(a.wz, b.z), float3(a.xy, b.y), float3(c.xy, d.y)' in shader
assert 'float w = upper.x, e = lower.z' in post and 'float n = upper.z, s = lower.x' in post
assert 'depthTex.GatherRed' in hiz


def check_gathers(width, height):
    def at(x, y):
        return (min(width - 1, max(x, 0)), min(height - 1, max(y, 0)))

    def gather(x, y):
        return at(x-1, y), at(x, y), at(x, y-1), at(x-1, y-1)

    # Include the one-texel overshoot allowed by temporal jitter.
    xs = {-1, 0, 1, width//2, width-2, width-1, width}
    ys = {-1, 0, 1, height//2, height-2, height-1, height}
    for y in ys:
        for x in xs:
            a, b = gather(x, y), gather(x+1, y)
            c, d = gather(x, y+1), gather(x+1, y+1)
            taps = [at(x+i, y+j) for j in (-1, 0, 1) for i in (-1, 0, 1)]
            assert [a[3], a[2], b[2], a[0], a[1], b[1], c[0], c[1], d[1]] == taps
            assert [a[1], a[0], d[2], a[2], d[0]] == [taps[i] for i in (4, 3, 5, 1, 7)]
            assert [d[3], d[2], d[0], d[1]] == [taps[i] for i in (4, 5, 7, 8)]


for dimensions in [(1, 1), (2, 1), (1, 73), (3, 5), (1919, 1079), (1920, 1080), (3840, 2160)]:
    check_gathers(*dimensions)
print('Hi-Z, geometry AA and TAA gather addresses agree at clamped edges and interior samples')

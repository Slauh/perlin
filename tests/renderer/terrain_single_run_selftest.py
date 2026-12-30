"""Check the indirect single-draw shortcut against a walk over every face group."""
from pathlib import Path

root = Path(__file__).resolve().parents[2] / "src/shaders"
for path in ("hlsl/terrain_cull_graph.hlsl", "slang/programs/terrain_cull.slang"):
    shader = (root / path).read_text()
    assert "if (needed == 1u && total != 0u && (!local || total <= kLocalIndexCount))" in shader
    assert "uint before = (visible & (0u - visible)) - 1u;" in shader
    assert "writeCommand(at, r.first + skip, length, local" in shader

cases = 0
for occupied in range(128):
    faces = [6 * (i + 1) if occupied & (1 << i) else 0 for i in range(7)]
    for mask in range(128):
        visible = occupied & mask
        empty = 127 ^ occupied
        filled = visible | (empty & ~(empty + (visible << 1)))
        needed = (filled & ~(filled << 1)).bit_count()
        runs = []
        offset = 36
        for i, n in enumerate(faces):
            if n and mask & (1 << i):
                if runs and sum(runs[-1]) == offset:
                    runs[-1][1] += n
                else:
                    runs.append([offset, n])
            offset += n
        assert len(runs) == needed
        if needed == 1 and visible != occupied:
            before = (visible & -visible) - 1
            skip = sum(n for i, n in enumerate(faces) if before & (1 << i))
            length = sum(n for i, n in enumerate(faces) if visible & (1 << i))
            assert runs == [[36 + skip, length]]
            cases += 1
print(f"16384 face masks passed, including {cases} partially visible single runs")

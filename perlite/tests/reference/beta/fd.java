// Test adapter for the supplied Beta 1.7.3 client. Its class and method names
// must match the obfuscated world interface expected by the original generator.
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.ArrayDeque;
import java.util.HashSet;
import java.util.Random;

public class fd {
    private static final long SEED = Long.getLong("beta.seed", 42L);
    private final byte[] grid = new byte[32 * 32 * 128];
    private int startX, startZ;
    public xa t = xa.a(0);
    private final xv climate = new xv(this);
    public boolean a;

    public long s() { return SEED; }
    public xv a() { return climate; }
    public boolean h(int x, int y, int z) {
        uu block = uu.m[a(x, y, z)];
        return block != null && block.bA.h() && block.d();
    }
    public boolean l(int x, int y, int z) { return y >= d(x, z); }
    public boolean d(int x, int y, int z) { return a(x, y, z) == 0; }
    public int e(int x, int y, int z) { return 0; }
    public int e(int x, int z) { return d(x, z); }
    public void b(int x, int y, int z, int u, int v, int w) {}
    public void j(int x, int y, int z) {}

    private int index(int x, int y, int z) {
        x -= startX;
        z -= startZ;
        if (x < 0 || z < 0 || y < 0 || x >= 32 || z >= 32 || y >= 128)
            return -1;
        return (x * 32 + z) * 128 + y;
    }

    public int a(int x, int y, int z) {
        int i = index(x, y, z);
        return i < 0 ? 0 : grid[i] & 255;
    }

    public int d(int x, int z) {
        int y = 128;
        while (y > 0 && a(x, y - 1, z) == 0)
            --y;
        return y;
    }

    public boolean c(int x, int y, int z, int id) {
        int i = index(x, y, z);
        if (i < 0)
            return false;
        grid[i] = (byte) id;
        return true;
    }

    public boolean f(int x, int y, int z, int id) { return c(x, y, z, id); }
    public boolean a(int x, int y, int z, int id, int meta) { return c(x, y, z, id); }
    public boolean b(int x, int y, int z, int id, int meta) { return c(x, y, z, id); }
    public ow b(int x, int y, int z) { return a(x, y, z) == 54 ? new js() : new cy(); }

    public ln f(int x, int y, int z) {
        var block = uu.m[a(x, y, z)];
        return block == null ? ln.a : block.bA;
    }

    // Vertical skylight for plant survival. No torch light or weather.
    public int m(int x, int y, int z) {
        int light = 15;
        for (int h = y + 1; h < 128; ++h) {
            int id = a(x, h, z);
            if (id == 18)
                --light;
            else if (id != 0 && id != 31 && (id < 37 || id > 40))
                return 0;
        }
        return Math.max(light, 0);
    }

    // Lake shores also receive light through adjacent air.
    public int a(eb sky, int x, int y, int z) {
        int direct = m(x, y, z);
        if (direct > 0)
            return direct;
        var queue = new ArrayDeque<int[]>();
        var seen = new HashSet<Integer>();
        queue.add(new int[]{x, y, z, 0});
        while (!queue.isEmpty()) {
            int[] cell = queue.removeFirst();
            int i = cell[0], j = cell[1], k = cell[2], depth = cell[3];
            int key = index(i, j, k);
            if (key < 0 || depth >= 15 || grid[key] != 0 || !seen.add(key))
                continue;
            int light = m(i, j, k) - depth;
            if (light > 0)
                return light;
            for (int delta = -1; delta <= 1; delta += 2) {
                queue.add(new int[]{i + delta, j, k, depth + 1});
                queue.add(new int[]{i, j + delta, k, depth + 1});
                queue.add(new int[]{i, j, k + delta, depth + 1});
            }
        }
        return 0;
    }

    private void copy(byte[][] columns, int cx, int cz, boolean load) {
        for (int x = 0; x < 32; ++x)
            for (int z = 0; z < 32; ++z) {
                byte[] column = columns[(cx + 9 + x / 16) * 18 + cz + 9 + z / 16];
                int local = (x % 16 * 16 + z % 16) * 128, offset = (x * 32 + z) * 128;
                if (load)
                    System.arraycopy(column, local, grid, offset, 128);
                else
                    System.arraycopy(grid, offset, column, local, 128);
            }
    }

    private void generate(OutputStream output) throws Exception {
        byte[][] columns = new byte[18 * 18][];
        yf generator = new yf(this, SEED);
        var field = yf.class.getDeclaredField("j");
        field.setAccessible(true);
        Random surface = (Random) field.get(generator);
        for (int x = -9; x <= 8; ++x)
            for (int z = -9; z <= 8; ++z) {
                kd[] biomes = climate.a(x * 16, z * 16, 16, 16);
                byte[] blocks = new byte[32768];
                generator.a(x, z, blocks, biomes, climate.a);
                surface.setSeed(x * 341873128712L + z * 132897987541L);
                generator.a(x, z, blocks, biomes);
                new sq().a(generator, this, x, z, blocks);
                columns[(x + 9) * 18 + z + 9] = blocks;
            }
        for (int x = -9; x <= 7; ++x)
            for (int z = -9; z <= 7; ++z) {
                startX = x * 16;
                startZ = z * 16;
                copy(columns, x, z, true);
                generator.a(generator, x, z);
                copy(columns, x, z, false);
            }
        for (int x = -5; x < 5; ++x)
            for (int z = -5; z < 5; ++z)
                output.write(columns[(x + 9) * 18 + z + 9]);
    }

    public static void main(String[] args) throws Exception {
        try (var out = Files.newOutputStream(Path.of(args[0]), StandardOpenOption.CREATE_NEW)) {
            new fd().generate(out);
        }
    }
}

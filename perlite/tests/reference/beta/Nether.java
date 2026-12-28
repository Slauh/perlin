import java.io.DataOutputStream;
import java.nio.file.Files;
import java.nio.file.Path;

public class Nether {
    public static void main(String[] args) throws Exception {
        fd world = new fd();
        qn generator = new qn(world, world.s());
        var field = qn.class.getDeclaredField("h");
        field.setAccessible(true);
        var random = (java.util.Random)field.get(generator);
        var gridField = fd.class.getDeclaredField("grid");
        gridField.setAccessible(true);
        byte[] grid = (byte[])gridField.get(world);
        byte[][] columns = new byte[121][];
        for (int x = -5; x <= 5; ++x)
            for (int z = -5; z <= 5; ++z) {
                byte[] blocks = new byte[32768];
                random.setSeed(x * 341873128712L + z * 132897987541L);
                generator.a(x, z, blocks);
                generator.b(x, z, blocks);
                new pk().a(generator, world, x, z, blocks);
                columns[(x + 5) * 11 + z + 5] = blocks;
            }
        try (var out = new DataOutputStream(Files.newOutputStream(Path.of(args[0])))) {
            for (int x = -5; x < 5; ++x)
                for (int z = -5; z < 5; ++z) {
                    byte[] blocks = new byte[32768];
                    random.setSeed(x * 341873128712L + z * 132897987541L);
                    generator.a(x, z, blocks);
                    generator.b(x, z, blocks);
                    new pk().a(generator, world, x, z, blocks);
                    out.write(blocks);
                    if (args.length > 1) {
                        for (int u=0;u<32;++u)
                            for (int v=0;v<32;++v)
                                System.arraycopy(columns[(x + 5 + u/16)*11 + z + 5 + v/16],
                                                 ((u&15)*16+(v&15))*128, grid, (u*32+v)*128,128);
                        // The southeast column is the last to load in this sweep.
                        random.setSeed((x+1L) * 341873128712L + (z+1L) * 132897987541L);
                        byte[] last = new byte[32768];
                        generator.a(x+1, z+1, last);
                        generator.b(x+1, z+1, last);
                        generator.a(generator,0,0);
                        for (int u=0;u<32;++u)
                            for (int v=0;v<32;++v)
                                System.arraycopy(grid, (u*32+v)*128,
                                                 columns[(x+5+u/16)*11+z+5+v/16],
                                                 ((u&15)*16+(v&15))*128,128);
                        out.write(grid);
                    }
                }
        }
    }
}

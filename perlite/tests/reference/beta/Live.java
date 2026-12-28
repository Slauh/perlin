import java.nio.file.Files;
import java.nio.file.Path;

// Compile separately from fd.java. This uses the JAR's own world, chunk cache,
// light queue and immediate fluid updates, with reproducible spawn probes.
public final class Live extends fd {
    private static long seed;

    @Override
    protected void c() {
        r.setSeed(seed);
        super.c();
    }

    private Live(wt store) {
        super(store, "Comparison", seed);
    }

    public static void main(String[] args) throws Exception {
        seed = Long.parseLong(args[0]);
        var root = Files.createTempDirectory(Path.of("."), "save");
        Live level = new Live(new hi(root.toFile()).a("Comparison", false));
        for (int x = -9; x <= 8; ++x)
            for (int z = -9; z <= 8; ++z) {
                level.a(x * 16, 64, z * 16);
                while (level.j()) {}
            }
        try (var out = Files.newOutputStream(Path.of(args[1]))) {
            for (int x = -5; x < 5; ++x)
                for (int z = -5; z < 5; ++z)
                    out.write(level.c(x, z).b);
        }
    }
}

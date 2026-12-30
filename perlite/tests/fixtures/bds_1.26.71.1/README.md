# Bedrock Dedicated Server 1.26.71.1 comparison

Each capture comes from a fresh world with structures enabled. The probe read all 256 columns of a chunk through the Script API. The comparison covers primary block identifiers and their complete exposed properties at every height, including air. A state-only difference means that both sides have the same identifier and different properties. The two error columns do not overlap.

## Reproduce the comparison

From the Perlite source directory, build the reference executable with tests enabled and run the checker against the included observations. The example assumes a single-configuration build in `build`.

```sh
cmake -S . -B build -DPERLITE_BUILD_TESTS=ON
cmake --build build --target bedrock_reference_columns
export PERLITE_BEHAVIOR_PACK=/path/to/local/bedrock-server
python3 tools/check_bds_worlds.py build/tests/bedrock_reference_columns ../resources/data
```

The checker exits with status 1 if any identifier or state differs. A missing, duplicate or out-of-bounds position also fails the comparison. Add `--raw` to inspect network palette states. The default uses the same derived properties as the plugin block API. For example, the Script API exposes the stone variant on granite even though the network palette encodes it in the identifier. The server keeps the network hashes unchanged.

## Local structure data

Set `PERLITE_BEHAVIOR_PACK` to the directory containing the local server’s `behavior_packs` folder or to a merged vanilla behavior pack with a `structures` directory. The generator reads End City, trial chamber and Nether fossil templates locally. Missing templates are skipped. This archive contains no server executable or structure templates.

## Scope

The 25 captures cover 12 End, seven Nether and six Overworld chunks. These are observations from running a server, independent of the generator. The checker reports differences in the current build. It excludes secondary liquids, block entities, actors, lighting and packet timing. A match on these chunks does not establish parity for other seeds or gameplay.

The most recent Nether comparison before the local template loader change measured 114 primary block differences across 229,376 positions. Four chunks matched exactly. The 12 End samples matched before the loader change. The current loader and trial chamber changes still require a full rerun. Overworld generation has known differences in cave features, plants, deposits and structures.

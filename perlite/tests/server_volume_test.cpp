#include "plugin/VolumeEdits.hpp"
#include "server/Server.hpp"
#include "support/ServerAccess.hpp"
#include "test_util.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/block/BlockTurn.hpp"

#include <algorithm>
#include <chrono>
#include <map>
#include <tuple>

using namespace perlin;
using namespace perlin::server;
using namespace perlin::server::testaccess;
using abi::Op;
using abi::Status;

namespace {
    const std::string owner = "volume_test", other = "other", directory;
    PluginCall ctx{owner, directory}, outsider{other, directory};

    abi::BlockVolume Box(int x1, int y1, int z1, int x2, int y2, int z2) {
        return {x1, y1, z1, x2, y2, z2, abi::Dimension::Overworld};
    }
    uint16_t Block(const std::string& state) {
        return BlockCatalog::Instance().Resolve(state);
    }
    std::string StateAt(Server& server, int x, int y, int z) {
        const auto block = server.blocks.Read({kOverworld, x, y, z});
        return block ? BlockCatalog::Instance().StateText(*block) : "";
    }
    std::expected<uint32_t, Status> Undo(Server& server, PluginCall& by, uint64_t handle) {
        return Call<Op::ServerVolumeUndo>(server, by, {handle}).transform([](const auto& r) {
            return r.restored;
        });
    }
    using Cells = std::map<std::tuple<int, int, int>, std::pair<uint16_t, uint16_t>>;
    Cells Snapshot(Server& server, const abi::BlockVolume& v) {
        Cells out;
        for (int x = v.x1; x <= v.x2; ++x)
            for (int y = v.y1; y <= v.y2; ++y)
                for (int z = v.z1; z <= v.z2; ++z) {
                    const BlockPos at{kOverworld, x, y, z};
                    out[{x, y, z}] = {server.blocks.Read(at).value_or(0), server.blocks.ReadLiquid(at)};
                }
        return out;
    }

    void TestTurns() {
        const auto& registry = BlockRegistry::Instance();
        size_t lost = 0, turned = 0;
        for (const auto& state : registry.Vanilla()) {
            const uint16_t once = TurnBlock(state.id, 1);
            turned += once != state.id;
            uint16_t block = state.id;
            for (int i = 0; i < 4; ++i)
                block = TurnBlock(block, 1);
            lost += block != state.id;
            CHECK(TurnBlock(state.id, 2) == TurnBlock(once, 1));
            CHECK(TurnBlock(once, -1) == state.id);
        }
        CHECK(lost == 0);
        CHECK(turned > 10000);
        const auto becomes = [](const char* name, const char* property, StateValue from, StateValue to) {
            const auto& registry = BlockRegistry::Instance();
            size_t seen = 0;
            for (const uint16_t block : registry.GameStates(name)) {
                const auto* value = registry.State(block, property);
                if (!value || *value != from)
                    continue;
                const auto* after = registry.State(TurnBlock(block, 1), property);
                CHECK(after && *after == to);
                ++seen;
            }
            CHECK(seen > 0);
        };
        const auto text = [](const char* s) {
            return StateValue(std::string(s));
        };
        becomes("minecraft:oak_stairs", "weirdo_direction", 3, 0);
        becomes("minecraft:trapdoor", "direction", 3, 0);
        becomes("minecraft:bed", "direction", 0, 1);
        becomes("minecraft:oak_log", "pillar_axis", text("x"), text("z"));
        becomes("minecraft:oak_log", "pillar_axis", text("y"), text("y"));
        becomes("minecraft:furnace", "minecraft:cardinal_direction", text("north"), text("east"));
        becomes("minecraft:torch", "torch_facing_direction", text("west"), text("north"));
        becomes("minecraft:lever", "lever_direction", text("up_north_south"), text("up_east_west"));
        becomes("minecraft:crafter", "orientation", text("west_up"), text("north_up"));
        becomes("minecraft:vine", "vine_direction_bits", 8, 1);
        becomes("minecraft:glow_lichen", "multi_face_direction_bits", 33, 5);
        becomes("minecraft:rail", "rail_direction", 9, 6);
        becomes("minecraft:standing_sign", "ground_sign_direction", 14, 2);
    }

    void TestFill(Server& server) {
        const auto box = Box(2, 80, 2, 9, 83, 9);
        CHECK(Put(server, 3, 81, 3, "gold_block"));
        CHECK(Put(server, 4, 81, 3, "torch"));
        const auto before = Snapshot(server, box);
        // The corners may come in any order.
        const auto fill = Call<Op::ServerVolumeFill>(server, ctx, {Box(9, 83, 2, 2, 80, 9), "stone", ""});
        CHECK(fill && fill->changed == 256 && fill->undoHandle != 0);
        CHECK(NameAt(server, 3, 81, 3) == "minecraft:stone" && NameAt(server, 10, 81, 3) == "minecraft:air");
        const auto again = Call<Op::ServerVolumeFill>(server, ctx, {box, "minecraft:stone", ""});
        CHECK(again && again->changed == 0 && again->undoHandle == 0);
        const auto some = Call<Op::ServerVolumeFill>(server, ctx, {Box(2, 80, 2, 2, 80, 5), "dirt", ""});
        const auto only = Call<Op::ServerVolumeFill>(server, ctx, {box, "glass", "dirt"});
        CHECK(some && only && only->changed == 4 && NameAt(server, 2, 80, 6) == "minecraft:stone");
        // Only its owner takes an edit back, and only once.
        CHECK(Undo(server, outsider, only->undoHandle).error() == Status::NotFound);
        CHECK(Undo(server, ctx, only->undoHandle) == 4u);
        CHECK(NameAt(server, 2, 80, 2) == "minecraft:dirt");
        CHECK(Undo(server, ctx, only->undoHandle).error() == Status::NotFound);
        CHECK(Undo(server, ctx, some->undoHandle) == 4u);
        CHECK(Undo(server, ctx, fill->undoHandle) == 256u);
        CHECK(Snapshot(server, box) == before);
        server.Tick();

        const auto refused = [&](const abi::BlockVolume& v, const char* block, const char* replace) {
            const auto r = Call<Op::ServerVolumeFill>(server, ctx, {v, block, replace});
            return r ? Status::Ok : r.error();
        };
        CHECK(refused(box, "not_a_block", "") == Status::BadArguments);
        CHECK(refused(box, "", "") == Status::BadArguments);
        CHECK(refused(box, "stone", "not_a_block") == Status::BadArguments);
        CHECK(refused(Box(0, 80, 0, 31, 112, 31), "stone", "") == Status::BadArguments);
        CHECK(refused(Box(-2147483647, 80, 0, 2147483647, 80, 0), "stone", "") == Status::BadArguments);
        CHECK(refused(Box(0, 9000, 0, 1, 9000, 1), "stone", "") == Status::BadArguments);
        CHECK(refused(Box(100000, 80, 0, 100001, 80, 1), "stone", "") == Status::Unavailable);
        auto nowhere = box;
        nowhere.dimension = static_cast<abi::Dimension>(9);
        CHECK(refused(nowhere, "stone", "") == Status::BadArguments);
    }

    void TestWater(Server& server) {
        const auto box = Box(2, 90, 2, 6, 92, 6);
        const BlockPos at{kOverworld, 4, 91, 4};
        server.blocks.Write(at, Block("oak_fence"));
        server.blocks.WriteLiquid(at, Block("water"));
        const auto before = Snapshot(server, box);
        const auto fill = Call<Op::ServerVolumeFill>(server, ctx, {box, "air", ""});
        CHECK(fill && fill->changed == 1 && NameAt(server, 4, 91, 4) == "minecraft:air");
        CHECK(Undo(server, ctx, fill->undoHandle) == 1u);
        CHECK(Snapshot(server, box) == before && server.blocks.ReadLiquid(at) == Block("water"));
        Call<Op::ServerVolumeFill>(server, ctx, {box, "air", ""});
    }

    void TestPaste(Server& server) {
        server.Tick();
        const auto put = [&](int x, int y, int z, const char* state) {
            server.blocks.Write({kOverworld, x, y, z}, Block(state));
        };
        // Three long, one deep: a furnace that faces north at the west end.
        put(2, 100, 2, "furnace[minecraft:cardinal_direction=north]");
        put(3, 100, 2, "stone");
        const auto copy = Call<Op::ServerVolumeCopy>(server, ctx, {Box(2, 100, 2, 4, 100, 2)});
        CHECK(copy && copy->blueprint != 0 && copy->blocks == 3);
        const auto paste = [&](int x, int z, int rotation, bool skipAir) {
            return Call<Op::ServerVolumePaste>(
                server, ctx, {copy->blueprint, abi::Dimension::Overworld, x, 100, z, rotation, skipAir});
        };
        const auto box = Box(6, 100, 6, 12, 100, 12);
        const auto before = Snapshot(server, box);
        const auto turned = paste(6, 6, 90, false);
        CHECK(turned && turned->changed == 2);
        CHECK(StateAt(server, 6, 100, 6).contains("furnace") && StateAt(server, 6, 100, 6).contains("east"));
        CHECK(NameAt(server, 6, 100, 7) == "minecraft:stone" && NameAt(server, 6, 100, 8) == "minecraft:air");
        const auto back = paste(8, 6, 180, false);
        CHECK(back && StateAt(server, 10, 100, 6).contains("south") &&
              NameAt(server, 9, 100, 6) == "minecraft:stone");
        const auto third = paste(12, 6, -90, false);
        CHECK(third && StateAt(server, 12, 100, 8).contains("west") &&
              NameAt(server, 12, 100, 7) == "minecraft:stone");
        // Air of the blueprint clears, unless it is skipped.
        put(8, 100, 10, "dirt");
        const auto kept = paste(6, 10, 0, true);
        CHECK(kept && kept->changed == 2 && NameAt(server, 8, 100, 10) == "minecraft:dirt");
        const auto cleared = paste(6, 10, 360, false);
        CHECK(cleared && cleared->changed == 1 && NameAt(server, 8, 100, 10) == "minecraft:air");
        CHECK(Undo(server, ctx, cleared->undoHandle) == 1u);
        CHECK(NameAt(server, 8, 100, 10) == "minecraft:dirt");
        put(8, 100, 10, "air");
        for (const auto* edit : {&kept, &third, &back, &turned})
            CHECK(Undo(server, ctx, (*edit)->undoHandle) == (*edit)->changed);
        CHECK(Snapshot(server, box) == before);
        CHECK(paste(6, 6, 45, false).error() == Status::BadArguments);
        CHECK(Call<Op::ServerVolumePaste>(server, outsider,
                                          {copy->blueprint, abi::Dimension::Overworld, 6, 100, 6, 0, false})
                  .error() == Status::NotFound);
        CHECK(Call<Op::ServerVolumePaste>(server, ctx,
                                          {copy->blueprint, abi::Dimension::Overworld, 6, 5000, 6, 0, false})
                  .error() == Status::BadArguments);
        // What a failed plugin kept is gone.
        server.volumes.Drop(owner);
        CHECK(paste(6, 6, 0, false).error() == Status::NotFound);
    }

    // The largest edits that plugins can make in one tick.
    void TestLimits(Server& server) {
        using Clock = std::chrono::steady_clock;
        const auto ms = [](Clock::time_point since) {
            return std::chrono::duration<double, std::milli>(Clock::now() - since).count();
        };
        const auto box = Box(0, 120, 0, 31, 151, 31);
        server.Tick();
        auto start = Clock::now();
        const auto fill = Call<Op::ServerVolumeFill>(server, ctx, {box, "stone", ""});
        const double filled = ms(start);
        CHECK(Undo(server, ctx, fill->undoHandle).error() == Status::Unavailable);
        server.volumes.Refill();
        CHECK(fill && fill->changed == VolumeEdits::kMostCells);
        start = Clock::now();
        CHECK(Undo(server, ctx, fill->undoHandle) == static_cast<uint32_t>(VolumeEdits::kMostCells));
        const double undone = ms(start);
        // The tick is used up, whoever asks. The next one has room again.
        CHECK(
            Call<Op::ServerVolumeFill>(server, outsider, {Box(0, 120, 0, 0, 120, 0), "stone", ""}).error() ==
            Status::Unavailable);
        start = Clock::now();
        server.Tick();
        const double ticked = ms(start);
        CHECK(Call<Op::ServerVolumeFill>(server, outsider, {Box(0, 120, 0, 0, 120, 0), "air", ""}));
        std::printf("volume: fill %.1f ms, undo %.1f ms, the tick after %.1f ms\n", filled, undone, ticked);

        // Old edits are forgotten before a plugin keeps too much.
        uint64_t first = 0;
        size_t edits = 0;
        for (bool stone = true; edits * VolumeEdits::kMostCells <= VolumeEdits::kMostKept; stone = !stone) {
            server.volumes.Refill();
            const auto edit = Call<Op::ServerVolumeFill>(server, ctx, {box, stone ? "stone" : "air", ""});
            CHECK(edit);
            if (!edit)
                return;
            first = first ? first : edit->undoHandle;
            ++edits;
        }
        CHECK(Undo(server, ctx, first).error() == Status::NotFound);
    }
}

int main() {
    ServerConfig config;
    config.generator = "flat";
    config.loopbackOnly = true;
    config.worldStorage = "none";
    config.maxThreads = 2;
    config.hostPluginsProvided = true;
    Server server(config);
    std::string error;
    if (!server.Start(error)) {
        std::fprintf(stderr, "server: %s\n", error.c_str());
        return 1;
    }
    for (int x = 0; x < 2; ++x)
        for (int z = 0; z < 2; ++z)
            CHECK(server.dimensions.World(kOverworld).Load({x, z}));
    TestTurns();
    TestFill(server);
    TestWater(server);
    TestPaste(server);
    TestLimits(server);
    server.Stop();
    return g_failed ? 1 : 0;
}

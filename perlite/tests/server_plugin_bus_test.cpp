#include "plugin/CustomProjectiles.hpp"
#include "plugin/ProjectileSweep.hpp"
#include "server/Server.hpp"
#include "support/LoopbackClient.hpp"
#include "support/ServerAccess.hpp"
#include "test_util.hpp"
#include "world/actor/component/Components.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

// The message bus between plugins, and the projectiles that plugins let fly.
using namespace perlin;
using namespace perlin::server;
using namespace perlin::server::testaccess;
using abi::Op;
using abi::Status;

namespace {
    namespace fs = std::filesystem;
    const std::string owner = "projectile_test", other = "other", directory;
    PluginCall ctx{owner, directory}, outsider{other, directory};

    struct BusHost {
        std::vector<std::string> said, failed;
        PluginHost host;

        explicit BusHost(const char* wasm, const fs::path& dir) {
            host.Ops().Handle<Op::Broadcast>(
                [this](PluginCall&, const abi::TextMessage& m) -> abi::host::Result<void> {
                    said.push_back(m.text);
                    return {};
                });
            host.OnFailed([this](const std::string& name) {
                failed.push_back(name);
            });
            for (const std::string number : {"1", "2", "3"}) {
                const std::string name = "bus" + number;
                fs::create_directories(dir / "data" / name);
                fs::copy_file(wasm, dir / (name + ".wasm"));
                std::ofstream(dir / "data" / name / "settings.json") << "{\"number\": \"" << number << "\"}";
            }
            host.LoadDirectory(dir.string());
        }
        // What was said after plugin `number` did it and the messages went out.
        std::vector<std::string> Do(uint64_t number, const std::string& order) {
            said.clear();
            host.Dispatch<abi::Event::PlayerChat>({number, "test", order});
            host.Pump();
            return said;
        }
    };

    void TestBus(const char* wasm) {
        if (!wasm) {
            std::fprintf(stderr, "skip bus test: no wasm path given\n");
            return;
        }
        using Lines = std::vector<std::string>;
        const fs::path dir = fs::temp_directory_path() / "perlite_server_bus";
        fs::remove_all(dir);
        fs::create_directories(dir);
        BusHost bus(wasm, dir);
        CHECK(bus.host.List().size() == 3);
        CHECK((bus.Do(1, "P") == Lines{"delivered 3", "bus1 !", "bus1 !", "bus1 !"}));
        CHECK(bus.Do(2, "S").empty());
        CHECK((bus.Do(1, "P") == Lines{"delivered 2", "bus1 !", "bus1 !"}));
        bus.Do(1, "S");
        CHECK((bus.Do(2, "P") == Lines{"delivered 1", "bus2 !"}));
        bus.Do(2, "L");
        CHECK((bus.Do(1, "P") == Lines{"delivered 2", "bus1 !", "bus1 !"}));
        // A failed plugin hears nothing more.
        bus.Do(3, "X");
        CHECK(bus.failed == Lines{"bus3"});
        CHECK((bus.Do(1, "P") == Lines{"delivered 1", "bus1 !"}));

        const std::string name = "bus1";
        PluginCall call{name, directory};
        const auto ask = [&](Op op, const auto& request) {
            abi::Writer in, out;
            in.write(request);
            return bus.host.Ops().Call(call, static_cast<uint32_t>(op), {in.Data(), in.Size()}, out, ~0u);
        };
        CHECK(ask(Op::PluginBusPublish, abi::PluginBusPublishRequest{"", {}}) == Status::BadArguments);
        CHECK(ask(Op::PluginBusPublish, abi::PluginBusPublishRequest{std::string(129, 'a'), {}}) ==
              Status::BadArguments);
        CHECK(ask(Op::PluginBusSubscribe, abi::PluginBusSubscribeRequest{"", true}) == Status::BadArguments);
        CHECK(ask(Op::PluginBusPublish,
                  abi::PluginBusPublishRequest{"test:ping", std::vector<uint8_t>((1u << 20) + 1)}) ==
              Status::BadArguments);
        // Messages that nobody took yet do not grow without end.
        Status last = Status::Ok;
        int sent = 0;
        for (; last == Status::Ok && sent < 100; ++sent)
            last = ask(Op::PluginBusPublish,
                       abi::PluginBusPublishRequest{"test:ping", std::vector<uint8_t>(1u << 20)});
        CHECK(last == Status::Unavailable && sent == 17);
        bus.host.UnloadAll();
        fs::remove_all(dir);
    }

    void TestSweep() {
        using sweep::Vec;
        const auto hit = sweep::Enter(Vec{0, 0.5, 0.5}, Vec{4, 0, 0}, Vec{2, 0, 0}, Vec{3, 1, 1});
        CHECK(hit && hit->t == 0.5 && hit->axis == 0 && hit->face == 4);
        const auto down = sweep::Enter(Vec{0.5, 3, 0.5}, Vec{0, -4, 0}, Vec{0, 0, 0}, Vec{1, 1, 1});
        CHECK(down && down->t == 0.5 && down->face == 1);
        CHECK(!sweep::Enter(Vec{0.5, 3, 0.5}, Vec{0, 4, 0}, Vec{0, 0, 0}, Vec{1, 1, 1}));
        CHECK(!sweep::Enter(Vec{0.5, 0.5, 0.5}, Vec{4, 0, 0}, Vec{0, 0, 0}, Vec{1, 1, 1}));
    }

    abi::CustomProjectile Ball(double x, double y, double z, double vx, double vy, double vz) {
        abi::CustomProjectile p;
        p.x = x;
        p.y = y;
        p.z = z;
        p.vx = vx;
        p.vy = vy;
        p.vz = vz;
        p.tag = "ball";
        return p;
    }

    void TestProjectiles(Server& server) {
        std::vector<abi::EventProjectileHit> hits;
        auto& flying = server.projectiles;
        const auto ticks = [&](int count) {
            for (int i = 0; i < count; ++i)
                flying.Tick([&](const auto& hit) {
                    hits.push_back(hit);
                });
        };
        const auto spawn = [&](const abi::CustomProjectile& p) {
            return Call<Op::ServerCustomProjectileSpawn>(server, ctx, {p}).transform([](const auto& r) {
                return r.id;
            });
        };
        const auto fill = [&](int x1, int y1, int z1, int x2, int y2, int z2, const char* block) {
            CHECK(Call<Op::ServerVolumeFill>(
                server, ctx, {{x1, y1, z1, x2, y2, z2, abi::Dimension::Overworld}, block, ""}));
        };
        fill(10, 95, 2, 10, 105, 12, "stone");

        // Straight into a wall, with its size.
        auto ball = Ball(4.5, 100.5, 5.5, 2, 0, 0);
        ball.radius = 0.25f;
        const auto id = spawn(ball);
        CHECK(id && *id != 0);
        ticks(2);
        CHECK(hits.empty() && flying.Count() == 1);
        ticks(1);
        CHECK(hits.size() == 1 && flying.Count() == 0);
        if (hits.size() == 1) {
            const auto& hit = hits[0];
            CHECK(hit.id == *id && hit.tag == "ball" && hit.kind == abi::AimKind::Block && hit.entity == 0);
            CHECK(std::abs(hit.x - 9.75) < 1e-9 && hit.blockX == 10 && hit.blockY == 100 && hit.blockZ == 5);
            CHECK(hit.face == abi::Face::West);
        }
        ticks(5);
        CHECK(hits.size() == 1);
        // A fast one does not pass through a thin wall.
        hits.clear();
        CHECK(spawn(Ball(4.5, 100.5, 5.5, 16, 0, 0)));
        ticks(1);
        CHECK(hits.size() == 1 && hits[0].blockX == 10);

        // Two bounces between two walls, the third contact ends it.
        fill(2, 95, 2, 2, 105, 12, "stone");
        hits.clear();
        ball = Ball(6.5, 100.5, 5.5, 3, 0, 0);
        ball.bounces = 2;
        CHECK(spawn(ball));
        ticks(20);
        CHECK(hits.size() == 3 && flying.Count() == 0);
        if (hits.size() == 3)
            CHECK(hits[0].face == abi::Face::West && hits[1].face == abi::Face::East &&
                  hits[2].face == abi::Face::West && hits[1].blockX == 2);

        // It falls, and stays above the ground that it bounces from.
        fill(3, 94, 2, 9, 94, 12, "stone");
        hits.clear();
        ball = Ball(6.5, 100.5, 5.5, 0, 0, 0);
        ball.gravity = 0.08f;
        ball.bounces = 1;
        CHECK(spawn(ball));
        ticks(60);
        CHECK(hits.size() == 2 && hits[0].face == abi::Face::Up && std::abs(hits[1].y - 95) < 1e-3);

        // Bodies, but not the owner.
        abi::ServerSpawnSpec pig;
        pig.type = "minecraft:pig";
        pig.x = 7.5;
        pig.y = 100;
        pig.z = 8.5;
        const auto target = Call<Op::ServerActorSpawn>(server, ctx, pig);
        CHECK(target);
        hits.clear();
        CHECK(spawn(Ball(4.5, 100.4, 8.5, 1, 0, 0)));
        ball = Ball(4.5, 100.4, 8.5, 1, 0, 0);
        ball.owner = target.value_or(0);
        ball.tag = "own";
        CHECK(spawn(ball));
        ticks(10);
        CHECK(hits.size() == 2);
        if (hits.size() == 2) {
            CHECK(hits[0].kind == abi::AimKind::Entity && hits[0].entity == *target &&
                  hits[0].face == abi::Face::West);
            CHECK(hits[1].tag == "own" && hits[1].kind == abi::AimKind::Block && hits[1].blockX == 10);
        }

        // Its time runs out without a hit.
        hits.clear();
        ball = Ball(6.5, 100.5, 5.5, 0, 0, 0);
        ball.lifetimeMs = 101;
        CHECK(spawn(ball));
        ticks(2);
        CHECK(flying.Count() == 1);
        ticks(1);
        CHECK(flying.Count() == 0 && hits.empty());

        const auto gone = spawn(Ball(6.5, 100.5, 5.5, 0, 0, 0));
        CHECK(Call<Op::ServerCustomProjectileRemove>(server, outsider, {*gone}).error() == Status::NotFound);
        CHECK(Call<Op::ServerCustomProjectileRemove>(server, ctx, {*gone}));
        CHECK(Call<Op::ServerCustomProjectileRemove>(server, ctx, {*gone}).error() == Status::NotFound);

        const auto refused = [&](auto&& change) {
            auto p = Ball(6.5, 100.5, 5.5, 0, 0, 0);
            change(p);
            const auto r = spawn(p);
            return r ? Status::Ok : r.error();
        };
        CHECK(refused([](auto& p) {
                  p.x = std::numeric_limits<double>::quiet_NaN();
              }) == Status::BadArguments);
        CHECK(refused([](auto& p) {
                  p.vx = 17;
              }) == Status::BadArguments);
        CHECK(refused([](auto& p) {
                  p.radius = 3;
              }) == Status::BadArguments);
        CHECK(refused([](auto& p) {
                  p.bounces = -1;
              }) == Status::BadArguments);
        CHECK(refused([](auto& p) {
                  p.gravity = std::numeric_limits<float>::infinity();
              }) == Status::BadArguments);
        CHECK(refused([](auto& p) {
                  p.owner = 999999;
              }) == Status::NotFound);
        CHECK(refused([](auto& p) {
                  p.x = 100000;
              }) == Status::Unavailable);

        for (size_t i = 0; i < CustomProjectiles::kMostOfOne; ++i)
            CHECK(spawn(Ball(6.5, 100.5, 5.5, 0, 0, 0)));
        CHECK(refused([](auto&) {}) == Status::Unavailable);
        flying.Drop(owner);
        CHECK(flying.Count() == 0);
    }

    // A plugin that the client hosts, and a player who sees what it does.
    void TestJoined(const char* wasm) {
        if (!wasm)
            return;
        const fs::path dir = fs::temp_directory_path() / "perlite_server_bus_world";
        fs::remove_all(dir);
        ServerConfig config;
        config.generator = "flat";
        config.loopbackOnly = true;
        config.worldStorage = "none";
        config.maxThreads = 2;
        config.nethernet = false;
        config.viewDistance = 2;
        config.dataDir = dir.string();
        config.hostPluginsProvided = true;
        config.hostPlugins.push_back({"bus", wasm, R"({"name":"bus","target":"server"})",
                                      static_cast<uint32_t>(abi::Permission::World)});
        Server server(config);
        std::string error;
        if (!server.Start(error)) {
            std::fprintf(stderr, "server: %s\n", error.c_str());
            ++g_failed;
            return;
        }
        {
            testclient::Client client(server, "Watcher");
            testclient::Join(client, 2);
            client.Send(proto::SetLocalPlayerAsInitializedPacket{});
            client.Settle(10);
            const auto players = server.players.InGame();
            CHECK(players.size() == 1);
            if (players.empty())
                return;
            const Session& player = *players.front();
            const int x = static_cast<int>(std::floor(player.X())),
                      z = static_cast<int>(std::floor(player.Z()));
            client.Take<proto::UpdateBlockPacket>();
            const auto wall = Call<Op::ServerVolumeFill>(
                server, ctx,
                {{x + 4, 98, z - 1, x + 4, 103, z + 1, abi::Dimension::Overworld}, "gold_block", ""});
            CHECK(wall && wall->changed == 18);
            client.Settle(2);
            CHECK(client.Take<proto::UpdateBlockPacket>().size() >= 18);

            auto ball = Ball(x + 0.5, 100.5, z + 0.5, 0.5, 0, 0);
            ball.trailParticle = "minecraft:basic_flame_particle";
            CHECK(Call<Op::ServerCustomProjectileSpawn>(server, ctx, {ball}));
            client.Settle(12);
            size_t trail = 0;
            for (const auto& particle : client.Take<proto::SpawnParticleEffectPacket>())
                trail += particle.particleName == ball.trailParticle;
            CHECK(trail == 7); // three and a half blocks, half a block in each tick
            // The plugin answers the event with a line of chat: the tag and the face.
            size_t told = 0;
            for (const auto& received : client.inbox) {
                const std::string body(received.body.begin(), received.body.end());
                told += received.id == proto::TextPacket::kId && body.contains("ball 4");
            }
            CHECK(told == 1);
            CHECK(client.malformed == 0 && !client.corrupt);

            // Every one of them needs the permission.
            for (const Op op :
                 {Op::ServerVolumeFill, Op::ServerVolumeCopy, Op::ServerVolumePaste, Op::ServerVolumeUndo,
                  Op::ServerCustomProjectileSpawn, Op::ServerCustomProjectileRemove}) {
                abi::Writer out;
                CHECK(server.plugins.Ops().Call(ctx, static_cast<uint32_t>(op), {}, out, 0) ==
                      Status::Denied);
            }
        }
        server.Stop();
        fs::remove_all(dir);
    }
}

int main(int argc, char** argv) {
    TestSweep();
    TestBus(argc > 1 ? argv[1] : nullptr);
    TestJoined(argc > 1 ? argv[1] : nullptr);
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
    CHECK(server.dimensions.World(kOverworld).Load({0, 0}));
    TestProjectiles(server);
    server.Stop();
    return g_failed ? 1 : 0;
}

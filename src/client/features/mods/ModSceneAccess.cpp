#include "client/features/mods/ModSceneState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/blocks/BlockCollision.hpp"
#include "client/systems/player/Interaction.hpp"
#include "client/systems/renderer/WeatherClimate.hpp"
#include "client/systems/sprites/UiAssets.hpp"
#include "world/level/Level.hpp"
#include "world/level/block/BlockPalette.hpp"
#include "world/level/lighting/LightRegistry.hpp"
#include "world/level/lighting/LightStore.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <thread>

namespace perlin {
    using abi::Op;
    using abi::Status;
    using mods::CallContext;
    namespace scene = mods::scene;

    namespace {
        constexpr double kWorldEdge = 30000000, kFarthestRay = 256;
        constexpr size_t kMostPieces = 256, kMostBursts = 256;
        constexpr uint32_t kMostParticles = 4096;
        constexpr auto kNoEnd = std::chrono::steady_clock::time_point::max();

        bool Within(float value, float low, float high) {
            return std::isfinite(value) && value >= low && value <= high;
        }

        bool InWorld(double x, double y, double z) {
            return mods::Finite(x, y, z) && std::abs(x) <= kWorldEdge && std::abs(z) <= kWorldEdge &&
                   std::abs(y) <= 4096;
        }

        bool InHeight(int32_t x, int32_t y, int32_t z) {
            return y >= Chunk::MIN_Y && y < Chunk::MIN_Y + Chunk::HEIGHT && InWorld(x, y, z);
        }

        uint32_t Argb(const glm::vec3& color) {
            uint32_t out = 0xFF;
            for (int i = 0; i < 3; ++i)
                out =
                    out << 8 | static_cast<uint32_t>(std::lround(std::clamp(color[i], 0.0f, 1.0f) * 255.0f));
            return out;
        }

        // Raycast looks at 64 cells at most, so a long way takes several steps.
        AimHit LongRaycast(const Level& level, const BlockLibrary& blocks, const glm::dvec3& from,
                           const glm::dvec3& dir, double reach) {
            constexpr double kStep = 32;
            const auto noBounds = [](const entity::Entity&) {
                return glm::vec2(0.0f);
            };
            AimHit hit;
            for (double way = 0; way < reach; way += kStep) {
                hit = Raycast(level, &blocks, {}, noBounds, from + dir * way, dir,
                              std::min(kStep, reach - way));
                if (hit.kind == AimHit::Kind::Block) {
                    hit.distance += way;
                    break;
                }
            }
            return hit;
        }

        // The mesh workers hold these locks for a moment while they light chunks.
        std::optional<uint8_t> HeldLight(Level& level, const LightRegistry& registry, int x, int y, int z,
                                         bool& loaded) {
            std::unique_lock lock(level.mutex, std::try_to_lock);
            if (!lock.owns_lock())
                return std::nullopt;
            const ChunkPos at{x >> 4, z >> 4};
            loaded = level.chunks.contains(at);
            if (!loaded)
                return uint8_t{0};
            LightStore& store = LightStore::For(level, registry);
            std::unique_lock storeLock(store.storeMutex, std::try_to_lock);
            if (!storeLock.owns_lock())
                return std::nullopt;
            ChunkLighting::Result light;
            store.ExtractHeld(level, at, y, y, light);
            return light.At(x & 15, y, z & 15);
        }
    }

    void ModHost::ModSceneState::RegisterQueries(ModHost& host) {
        auto& scope = host.scope;

        scope.Register(Op::ClientRaycast, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::ClientRaycastRequest>();
            glm::dvec3 dir(in.dx, in.dy, in.dz);
            const double length = glm::length(dir);
            if (!r.Ok() || !InWorld(in.x, in.y, in.z) || !std::isfinite(length) || length < 1e-9 ||
                !std::isfinite(in.maxDistance) || in.maxDistance < 0)
                return Status::BadArguments;
            if (!host.modLevel || !host.deps.levelRenderer)
                return Status::Unavailable;
            dir /= length;
            const glm::dvec3 from(in.x, in.y, in.z);
            const Level& level = *host.modLevel;
            const auto& blocks = host.deps.levelRenderer->Blocks();
            double reach = std::min<double>(in.maxDistance, kFarthestRay);

            abi::RaycastHit out;
            const auto found = [&](abi::AimKind kind, const glm::dvec3& point, double distance) {
                out.hit = true;
                out.kind = kind;
                out.x = point.x;
                out.y = point.y;
                out.z = point.z;
                out.distance = static_cast<float>(distance);
                reach = distance;
            };
            const auto block = [&](const glm::ivec3& cell, int face, std::string name) {
                out.blockX = cell.x;
                out.blockY = cell.y;
                out.blockZ = cell.z;
                out.face = static_cast<abi::Face>(face);
                out.blockName = std::move(name);
            };
            if (const AimHit hit = LongRaycast(level, blocks, from, dir, reach);
                hit.kind == AimHit::Kind::Block) {
                found(abi::AimKind::Block, hit.point, hit.distance);
                block({hit.bx, hit.by, hit.bz}, hit.face,
                      std::string(BlockRegistry::Instance().Name(level.GetBlock(hit.bx, hit.by, hit.bz))));
            }
            if (in.includeFluids) {
                const LevelCollision shapes(level, &blocks);
                scene::WalkCells(from, dir, reach, [&](const glm::ivec3& cell) {
                    const auto shape = shapes.Query(cell.x, cell.y, cell.z);
                    if (shape.fluid == 0)
                        return false;
                    const bool deep = shapes.Query(cell.x, cell.y + 1, cell.z).fluid == shape.fluid;
                    // For movement a source fills its block, but it is drawn lower than that.
                    const double height = deep ? 1.0 : std::min(8.0 / 9.0, double(shape.fluidLevel));
                    const glm::dvec3 low(cell);
                    const auto hit = scene::HitBox(from, dir, low, low + glm::dvec3(1, height, 1));
                    if (!hit || hit->distance > reach)
                        return false;
                    found(abi::AimKind::Block, from + dir * hit->distance, hit->distance);
                    block(cell, hit->face, shape.fluid == 2 ? "minecraft:lava" : "minecraft:water");
                    return true;
                });
            }
            if (in.includeEntities) {
                std::vector<entity::Entity> actors;
                (host.modLive ? host.modLive->Entities() : host.deps.previewEntities).Snapshot(actors);
                const AimHit hit = Raycast(
                    level, &blocks, actors,
                    [&](const entity::Entity& e) {
                        const auto box = host.deps.entityRenderer.HitBox(e);
                        return glm::vec2(box.first, box.second);
                    },
                    from, dir, reach, reach);
                if (hit.kind == AimHit::Kind::Entity) {
                    out = {};
                    found(abi::AimKind::Entity, hit.point, hit.distance);
                    out.entity = hit.entity;
                }
            }
            w.write(abi::ClientRaycastResponse{std::move(out)});
            return Status::Ok;
        });

        scope.Register(Op::ClientBiomeGet, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::ClientBiomeGetRequest>();
            if (!r.Ok() || !InHeight(in.x, in.y, in.z))
                return Status::BadArguments;
            if (!host.modLevel || !host.deps.levelRenderer)
                return Status::Unavailable;
            bool loaded = false;
            host.modLevel->GetBlock(in.x, in.y, in.z, loaded);
            if (!loaded)
                return Status::NotFound;
            const BiomeTints& tints = host.deps.levelRenderer->Tints();
            std::optional<BiomeWeather> fromServer;
            const auto id = host.modLevel->GetBiomeWithWeather(in.x, in.y, in.z, fromServer);
            abi::BiomeSample out;
            out.name = tints.NameForId(id);
            const bool java = host.modLive && host.modLive->Rules().fixedBiomeClimate;
            const auto climate = ResolveWeatherClimateByName(fromServer, &tints, out.name, java);
            out.temperature = climate.temperature;
            out.rainfall = climate.downfall;
            out.waterColor = Argb(glm::make_vec3(tints.Water(out.name).data()));
            // The colours of a clear noon.
            EnvironmentInput noon;
            if (host.modLive)
                noon.dimension =
                    static_cast<Dimension>(std::clamp(host.modLive->World().DimensionId(), 0, 2));
            if (const auto* look = tints.Appearance(out.name)) {
                if (look->sky)
                    noon.biomeSkyColor = glm::make_vec3(look->sky->data());
                if (!look->fog.empty() && host.deps.airFogColor)
                    noon.biomeFogColor = host.deps.airFogColor(look->fog);
            }
            const Environment env = SampleEnvironment(noon);
            out.skyColor = Argb(env.skyColor);
            out.fogColor = Argb(env.fogColor);
            w.write(abi::ClientBiomeGetResponse{std::move(out)});
            return Status::Ok;
        });

        scope.Register(Op::ClientLightSample, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::ClientLightSampleRequest>();
            if (!r.Ok() || !InHeight(in.x, in.y, in.z))
                return Status::BadArguments;
            if (!host.modLevel || !host.deps.lighting)
                return Status::Unavailable;
            constexpr int kTries = 20;
            for (int i = 0; i < kTries; ++i) {
                bool loaded = false;
                const auto light = HeldLight(*host.modLevel, *host.deps.lighting, in.x, in.y, in.z, loaded);
                if (light) {
                    if (!loaded)
                        return Status::NotFound;
                    w.write(abi::ClientLightSampleResponse{
                        {static_cast<uint8_t>(ChunkLighting::Result::Block(*light)),
                         static_cast<uint8_t>(ChunkLighting::Result::Sky(*light))}});
                    return Status::Ok;
                }
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
            return Status::Unavailable;
        });
    }

    void ModHost::ModSceneState::RegisterShown(ModHost& host) {
        auto& scope = host.scope;
        // Stores one value under its id. A plugin has only so many of a kind.
        const auto keep = [this](auto& list, const std::string& plugin, const auto& id, auto value,
                                 std::chrono::steady_clock::time_point until) {
            std::lock_guard lock(mutex);
            if (!list.Has(plugin, id) && list.Count(plugin) >= kMostPieces)
                return Status::Failed;
            list.Set(plugin, id, std::move(value), until);
            return Status::Ok;
        };
        const auto erase = [this](auto& list, const std::string& plugin, const auto& id) {
            std::lock_guard lock(mutex);
            return list.Erase(plugin, id) ? Status::Ok : Status::NotFound;
        };
        const auto hasImage = [](const std::string& path) {
            Texture image;
            return ui::UiAssets::Instance().Image(path, image) && !image.pixels.empty();
        };

        scope.Register(Op::DynamicLightSet, [=, this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto light = r.read<abi::DynamicLightSetRequest>().light;
            if (!r.Ok() || !InWorld(light.x, light.y, light.z) || !Within(light.r, 0, 1) ||
                !Within(light.g, 0, 1) || !Within(light.b, 0, 1) || !Within(light.radius, 0.1f, 128) ||
                !Within(light.intensity, 0, 16) || !Within(light.flicker, 0, 1))
                return Status::BadArguments;
            if (!host.modLevel)
                return Status::Unavailable;
            return keep(lights, ctx.plugin, light.id, light, kNoEnd);
        });
        scope.Register(Op::DynamicLightRemove, [=, this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::DynamicLightRemoveRequest>();
            return r.Ok() ? erase(lights, ctx.plugin, in.id) : Status::BadArguments;
        });
        scope.Register(Op::DynamicLightClear, [this](CallContext& ctx, abi::Reader&, abi::Writer&) {
            std::lock_guard lock(mutex);
            lights.Drop(ctx.plugin);
            return Status::Ok;
        });

        scope.Register(Op::ParticleBurstSpawn, [this, &host](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ParticleBurstSpawnRequest>().burst;
            if (!r.Ok() || in.particle.empty() || in.particle.size() > 128 || !InWorld(in.x, in.y, in.z) ||
                !Within(in.vx, -100, 100) || !Within(in.vy, -100, 100) || !Within(in.vz, -100, 100) ||
                !Within(in.spread, 0, 64) || in.count == 0 || in.count > kMostParticles ||
                !Within(in.scale, 0.01f, 64) || !Within(in.r, 0, 1) || !Within(in.g, 0, 1) ||
                !Within(in.b, 0, 1) || !Within(in.a, 0, 1) || in.lifetimeMs > 600000)
                return Status::BadArguments;
            if (!host.modLevel)
                return Status::Unavailable;
            const auto kind = particle::ParticleSystem::KindNamed(in.particle);
            if (!kind)
                return Status::NotFound;
            particle::ParticleSystem::Burst burst;
            burst.at = {in.x, in.y, in.z};
            burst.velocity = {in.vx, in.vy, in.vz};
            burst.spread = in.spread;
            burst.count = in.count;
            burst.scale = in.scale;
            burst.colour = {in.r, in.g, in.b, in.a};
            burst.lifetime = static_cast<int>((in.lifetimeMs + 49) / 50);
            std::lock_guard lock(mutex);
            if (bursts.size() >= kMostBursts)
                return Status::Failed;
            bursts.emplace_back(*kind, burst);
            return Status::Ok;
        });

        scope.Register(Op::WorldDecalSet, [=, this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto decal = r.read<abi::WorldDecalSetRequest>().decal;
            const int face = static_cast<int>(decal.face);
            if (!r.Ok() || decal.texture.empty() || decal.texture.size() > 512 || face < 0 || face > 5 ||
                !InWorld(decal.x, decal.y, decal.z) || !Within(decal.size, 0.01f, 16) ||
                !Within(decal.rotation, -36000, 36000) || !Within(decal.alpha, 0, 1))
                return Status::BadArguments;
            if (!host.modLevel)
                return Status::Unavailable;
            if (!hasImage(decal.texture))
                return Status::NotFound;
            const auto end =
                decal.lifetimeMs ? mods::OverrideNow() + std::chrono::milliseconds(decal.lifetimeMs) : kNoEnd;
            const uint64_t id = decal.id;
            return keep(decals, ctx.plugin, id, std::move(decal), end);
        });
        scope.Register(Op::WorldDecalRemove, [=, this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::WorldDecalRemoveRequest>();
            return r.Ok() ? erase(decals, ctx.plugin, in.id) : Status::BadArguments;
        });

        scope.Register(Op::ClientWaypointSet,
                       [=, this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
                           auto point = r.read<abi::ClientWaypointSetRequest>().waypoint;
                           if (!r.Ok() || point.id.empty() || point.id.size() > 64 ||
                               point.label.size() > 256 || point.icon.size() > 512 ||
                               !InWorld(point.x, point.y, point.z) || !Within(point.maxDistance, 0, 1.0e8f))
                               return Status::BadArguments;
                           if (!host.modLevel)
                               return Status::Unavailable;
                           if (!point.icon.empty() && !hasImage(point.icon))
                               return Status::NotFound;
                           const std::string id = point.id;
                           return keep(waypoints, ctx.plugin, id, std::move(point), kNoEnd);
                       });
        scope.Register(Op::ClientWaypointRemove, [=, this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ClientWaypointRemoveRequest>();
            return r.Ok() && !in.id.empty() ? erase(waypoints, ctx.plugin, in.id) : Status::BadArguments;
        });
        scope.Register(Op::ClientWaypointClear, [this](CallContext& ctx, abi::Reader&, abi::Writer&) {
            std::lock_guard lock(mutex);
            waypoints.Drop(ctx.plugin);
            return Status::Ok;
        });

        scope.Register(Op::ClientAtmosphereSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto look = r.read<abi::ClientAtmosphereSetRequest>().atmosphere;
            if (!r.Ok() || !scene::ValidAtmosphere(look))
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (look.enabled)
                atmosphere.Set(ctx.plugin, look, kNoEnd);
            else
                atmosphere.Drop(ctx.plugin);
            return Status::Ok;
        });
        scope.Register(Op::ClientAtmosphereClear, [this](CallContext& ctx, abi::Reader&, abi::Writer&) {
            std::lock_guard lock(mutex);
            atmosphere.Drop(ctx.plugin);
            return Status::Ok;
        });
    }

    // Places mean nothing in another world or dimension.
    void ModHost::ModSceneState::SyncWorld(ModHost& host, GameSession* live) {
        const Level* now = host.modLevel;
        const int where = live ? live->World().DimensionId() : -1;
        const uint64_t cleared = now ? now->clearCounter.load(std::memory_order_acquire) : 0;
        if (now == level && where == dimension && cleared == generation)
            return;
        level = now;
        dimension = where;
        generation = cleared;
        lights.Clear();
        decals.Clear();
        waypoints.Clear();
        bursts.clear();
    }

    void ModHost::SetupModScene() {
        sceneArea = std::make_shared<ModSceneState>();
        sceneArea->RegisterQueries(*this);
        sceneArea->RegisterShown(*this);
        sceneArea->RegisterPasses(*this);
    }

    void ModHost::PumpModScene(GameSession* live) {
        if (!sceneArea)
            return;
        auto& state = *sceneArea;
        std::lock_guard lock(state.mutex);
        state.SyncWorld(*this, live);
        state.decals.Expire(mods::OverrideNow());
        for (const auto& [kind, burst] : state.bursts)
            deps.particles.SpawnBurst(kind, burst);
        state.bursts.clear();
        state.RunPasses(*this);
    }

    void ModHost::DropModScene(const std::string& plugin) {
        if (!sceneArea)
            return;
        auto& state = *sceneArea;
        std::lock_guard lock(state.mutex);
        state.lights.Drop(plugin);
        state.decals.Drop(plugin);
        state.waypoints.Drop(plugin);
        state.atmosphere.Drop(plugin);
        if (const auto own = state.passes.find(plugin); own != state.passes.end()) {
            for (auto& [id, pass] : own->second.byId)
                ModSceneState::HidePass(deps.gpuHub, plugin, pass);
            state.passes.erase(own);
        }
    }
}

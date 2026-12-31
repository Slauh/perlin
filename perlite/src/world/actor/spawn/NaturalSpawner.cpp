#include "server/level/Daylight.hpp"
#include "server/level/WorldLight.hpp"
#include "world/actor/spawn/AnimalAppearance.hpp"
#include "world/actor/spawn/SpawnDistance.hpp"
#include "world/actor/spawn/SpawnGround.hpp"
#include "world/actor/spawn/NaturalSpawner.hpp"

#include "network/session/Session.hpp"
#include "world/actor/BlockShape.hpp"
#include "world/actor/access/Body.hpp"
#include "world/actor/access/Level.hpp"
#include "world/actor/access/Random.hpp"
#include "world/actor/access/Roster.hpp"
#include "world/actor/component/Components.hpp"
#include "world/actor/mob/MobDef.hpp"
#include "world/actor/mob/VanillaEntities.hpp"
#include "world/actor/spawn/Spawner.hpp"
#include "world/level/block/Blocks.hpp"
#include "world/level/chunk/Chunk.hpp"
#include "world/level/levelgen/bedrock/SpawnRules.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace perlin::server::actor {
    namespace {
        using Rules = bedrock::SpawnRules;

        constexpr int animalRadius = 8;
        constexpr uint64_t PopulationKey(int x, int z) {
            return (uint64_t(uint32_t(x)) << 32) | uint32_t(z);
        }

        struct Candidate {
            Rules::Context context;
            std::string ground;
            int y = 0;
        };


        bool growsUp(const MobDef& def) {
            const auto* vanilla = VanillaEntities::Instance().Get(def.id);
            return vanilla && vanilla->animal.growTicks > 0;
        }

        Rules::Category categoryOf(const std::string& name) {
            return name == "monster" || name == "water_monster" ? Rules::Category::Monster
                   : name == "water_creature"                   ? Rules::Category::Water
                   : name == "ambient"                          ? Rules::Category::Ambient
                                                                : Rules::Category::Creature;
        }

        double nearestPlayerSquared(const Level& level, int x, int y, int z) {
            const auto& config = level.server.config;
            const double eye = config.Beta() || config.generator == "java" ? 0.0 : kEyeHeight;
            double nearest = std::numeric_limits<double>::infinity();
            level.eachPlayer([&](const Session* player) {
                if (!player->Spectator()) {
                    const double dx = player->X() - x - 0.5, dy = player->Y() - eye - y, dz = player->Z() - z - 0.5;
                    nearest = std::min(nearest, dx * dx + dy * dy + dz * dz);
                }
            });
            return nearest;
        }

        // What the spawn rules ask about a place; nothing when no mob of this kind fits there.
        int spawnLight(const Level& level, int x, int y, int z, bool testDarkness = false) {
            const auto& server = level.server;
            if (server.config.Beta() || server.config.generator == "java")
                return level.dark(x, y, z) ? 0 : (level.day() ? 15 : 7);
            const auto sun = Daylight::at(server.clock.TimeOfDay(), level.rule("dodaylightcycle"),
                                          server.weather.Raining(), server.weather.Thundering());
            const int sky = level.dimension == kOverworld ? 15 - sun.darkening : 0;
            if (!testDarkness)
                return lighting::measure<7>(level.blocks(), server.blockRules, {level.dimension, x, y, z}, sky);
            return lighting::measure<1>(level.blocks(), server.blockRules, {level.dimension, x, y, z}, sky);
        }

        bool carries(const Level& level, uint16_t block) {
            return carriesSpawns(block, level.server.blockRules[block].emission);
        }

        // Where the first mob below the sky stands: under the crown of a tree, but not on its trunk.
        int openGround(const Level& level, int x, int z) {
            const int ground = level.groundY(x, z);
            if (ground <= kMinY) {
                return kMinY - 1;
            }
            const uint16_t below = level.block(x, ground - 1, z);
            const bool free =
                BlockLiquid(below) || (carries(level, below) && !BlockLeaves(level.block(x, ground, z)));
            return free ? ground : kMinY - 1;
        }

        std::optional<Candidate> candidateAt(const Level& level, int x, int y, int z, bool aquatic,
                                             bool newLand) {
            const auto* column = level.blocks().Column(x >> 4, z >> 4);
            if (!column || y <= kMinY || y >= kMinY + kHeight - 1) {
                return std::nullopt;
            }
            const auto& blocks = BlockRegistry::Instance();
            const uint16_t here = level.block(x, y, z), below = level.block(x, y - 1, z);
            const std::string name = blocks.Name(here);
            const bool water = name.ends_with(":water") || name.ends_with(":flowing_water");
            if (aquatic != water ||
                (!water && (BlockSolid(here) || BlockLiquid(here) || !carries(level, below)))) {
                return std::nullopt;
            }
            if (!newLand) {
                const double distance = nearestPlayerSquared(level, x, y, z);
                const auto& config = level.server.config;
                const bool bedrock = !config.Beta() && config.generator != "java";
                if (bedrock ? !spawnDistance::allowed(distance, config.tickDistance) : distance < 24 * 24)
                    return std::nullopt;
            }
            const bool onSurface = water ? y >= level.surfaceY(x, z) - 12 : y == openGround(level, x, z);
            const int light = spawnLight(level, x, y, z, water && y <= 30);
            const int biome = column->BlockNetBiome(x & 15, y, z & 15);
            return Candidate{
                {biome, y, light, level.difficulty(), onSurface, water, {}}, blocks.Name(below), y};
        }

    }

    bool NaturalSpawner::crowded(double x, double y, double z) const {
        const auto& actors = world->ctx().get<Roster>().actors;
        return std::ranges::any_of(actors, [&](entt::entity actor) {
            if (!world->valid(actor) || world->all_of<Dying>(actor)) {
                return false;
            }
            const auto& at = world->get<Position>(actor);
            return std::abs(at.x - x) < 1.0 && std::abs(at.z - z) < 1.0 && std::abs(at.y - y) < 2.0;
        });
    }

    bool NaturalSpawner::fits(const MobDef& def, double x, double y, double z) const {
        return !world->ctx().get<Level>().collides(bodyOf(def, nullptr, false), x, y, z) && !crowded(x, y, z);
    }

    void NaturalSpawner::tickDungeons(SpawnClock& clock) const {
        const auto& level = world->ctx().get<Level>();
        auto& random = world->ctx().get<Random>();
        const auto& blocks = BlockRegistry::Instance();
        for (auto it = clock.dungeons.begin(); it != clock.dungeons.end();) {
            auto& [at, room] = *it;
            if (!level.loaded(at.x, at.z) ||
                blocks.Name(level.block(at.x, at.y, at.z)) != "minecraft:mob_spawner") {
                it = clock.dungeons.erase(it);
                continue;
            }
            ++it;
            if (!level.difficulty() || nearestPlayerSquared(level, at.x, at.y, at.z) > 16 * 16)
                continue;
            if (room.delay > 0) {
                --room.delay;
                continue;
            }
            const auto* def = FindMob(room.mob.c_str());
            if (!def)
                continue;
            int nearby = 0;
            eachOf(*world, world->ctx().get<Roster>().actors, [&](entt::entity entity) {
                const auto* type = world->try_get<Definition>(entity);
                if (!type || type->def != def)
                    return;
                const auto& p = world->get<Position>(entity);
                if (std::abs(p.x - at.x) <= 8 && std::abs(p.z - at.z) <= 8 && std::abs(p.y - at.y) <= 4)
                    ++nearby;
            });
            bool reset = nearby >= 6;
            for (int i = 0; i < 4 && nearby < 6; ++i) {
                const double x = at.x + random.between(-2, 2) + random.between(-2, 2);
                const int y = at.y + random.pick(-1, 1);
                const double z = at.z + random.between(-2, 2) + random.between(-2, 2);
                if (!level.loaded(x, z) || spawnLight(level, int(std::floor(x)), y, int(std::floor(z))) > 7 ||
                    !fits(*def, x, y, z))
                    continue;
                if (Spawner(*world).mob(room.mob, x, y, z, false)) {
                    ++nearby;
                    reset = true;
                }
            }
            room.delay = reset ? 200 + random.below(600) : 0;
        }
    }

    void NaturalSpawner::betaPack(const std::string& category, const Place& at, bool newLand) const {
        const auto& level = world->ctx().get<Level>();
        if (level.dimension != kOverworld)
            return;
        auto& random = world->ctx().get<Random>();
        const bool animal = category == "creature", water = category == "water_creature";
        const char* name;
        if (animal) {
            constexpr const char* animals[] = {"minecraft:sheep", "minecraft:pig", "minecraft:chicken",
                                               "minecraft:cow"};
            name = animals[random.below(4)];
            const auto* column = level.blocks().Column(at.x >> 4, at.z >> 4);
            if (!column)
                return;
            const auto biome = column->NetBiome(at.x & 15, at.z & 15);
            if ((biome == 4 || biome == 5) && random.oneIn(21))
                name = "minecraft:wolf";
        } else if (water) {
            name = "minecraft:squid";
        } else if (category == "monster") {
            constexpr const char* monsters[] = {"minecraft:spider", "minecraft:zombie",
                                                "minecraft:skeleton", "minecraft:creeper"};
            name = monsters[random.below(4)];
        } else
            return;
        const auto* def = FindMob(name);
        if (!def)
            return;
        for (int n = 0; n < 4; ++n) {
            const int x = at.x + random.pick(-4, 4), z = at.z + random.pick(-4, 4);
            if (!level.loaded(x, z))
                continue;
            const int y = animal ? openGround(level, x, z) : water ? level.surfaceY(x, z) - 2 : at.y;
            if (y <= 0 || y >= 127)
                continue;
            const auto candidate = candidateAt(level, x, y, z, water, newLand);
            if (!candidate)
                continue;
            if (animal && (candidate->context.brightness <= 8 || candidate->ground != "minecraft:grass_block"))
                continue;
            if (!animal && !water && candidate->context.brightness > 0)
                continue;
            if (fits(*def, x + 0.5, y, z + 0.5))
                Spawner(*world).mob(name, x + 0.5, y, z + 0.5, false);
        }
    }

    void NaturalSpawner::pack(const std::string& category, const Place& at, bool newLand) const {
        const auto& level = world->ctx().get<Level>();
        auto& random = world->ctx().get<Random>();
        if (level.server.config.Beta())
            return betaPack(category, at, newLand);
        const Rules* rules = level.blocks().Backend().BedrockSpawns();
        if (!rules || rules->Empty()) {
            return;
        }
        const auto group = categoryOf(category);
        const bool aquatic = group == Rules::Category::Water || category == "water_monster";
        const int surface = level.surfaceY(at.x, at.z);
        const auto anyDepth = [&] {
            return kMinY + 2 + random.below(surface - kMinY - 2);
        };
        int y = aquatic ? surface - 2 : newLand ? openGround(level, at.x, at.z) : at.y;
        if (aquatic && surface > kMinY + 8 && random.oneIn(3)) {
            y = anyDepth();
        }
        if (group == Rules::Category::Ambient) {
            // The ambient category includes cave bats, which must not be selected at the surface.
            if (surface <= kMinY + 4) {
                return;
            }
            y = anyDepth();
            while (y > kMinY + 1 && !BlockSolid(level.block(at.x, y - 1, at.z))) {
                --y;
            }
        }
        auto center = candidateAt(level, at.x, y, at.z, aquatic, newLand);
        if (!center) {
            return;
        }
        center->context.ground = center->ground;

        const auto eligible = [&](const Rules::Rule& rule, const Candidate& place) {
            if (rule.category != group || !rule.Matches(place.context)) {
                return false;
            }
            const MobDef* def = FindMob(rule.type.c_str());
            return def && ((def->flags & mobflag::Aquatic) != 0) == aquatic;
        };
        std::vector<const Rules::Rule*> candidates;
        int64_t weight = 0;
        for (const size_t index : rules->Candidates(center->context.biome)) {
            if (const auto& rule = rules->At(index); eligible(rule, *center)) {
                candidates.push_back(&rule);
                weight += rule.weight;
            }
        }
        if (weight <= 0) {
            return;
        }
        int64_t pick = std::uniform_int_distribution<int64_t>(0, weight - 1)(random.engine);
        const auto found = std::ranges::find_if(candidates, [&](const Rules::Rule* rule) {
            return (pick -= rule->weight) < 0;
        });
        const Rules::Rule& chosen = **found;
        const int count = random.pick(chosen.minCount, chosen.maxCount);
        std::vector<std::pair<int, int>> taken;
        for (int i = 0; i < count; ++i) {
            const int x = at.x + random.below(7) - 3;
            const int z = at.z + random.below(7) - 3;
            if (std::ranges::find(taken, std::pair(x, z)) != taken.end()) {
                continue;
            }
            const bool onLand = newLand && group == Rules::Category::Creature && !aquatic;
            auto place =
                candidateAt(level, x, onLand ? openGround(level, x, z) : center->y, z, aquatic, newLand);
            if (!place) {
                continue;
            }
            place->context.ground = place->ground;
            // A pack crossing a biome boundary still has to satisfy that biome's tag filter.
            const auto local = rules->Candidates(place->context.biome);
            const bool sameRule = std::ranges::any_of(local, [&](size_t index) {
                return &rules->At(index) == &chosen;
            });
            if (!sameRule || !eligible(chosen, *place)) {
                continue;
            }
            const MobDef* def = FindMob(chosen.type.c_str());
            if (!def || !fits(*def, x + 0.5, place->y, z + 0.5)) {
                continue;
            }
            taken.emplace_back(x, z);
            const bool animal = group == Rules::Category::Creature;
            const auto mob = Spawner(*world).mob(chosen.type, x + 0.5, place->y, z + 0.5, animal);
            const int interval = level.server.config.generator == "java" || level.server.config.Beta()
                                     ? 20 : appearance::babyInterval(def->id);
            if (mob && animal && growsUp(*def) && random.oneIn(interval)) {
                mob.emplace<Baby>();
            }
        }
    }

    void NaturalSpawner::populate(int chunkX, int chunkZ) const {
        const auto key = PopulationKey(chunkX, chunkZ);
        auto& random = world->ctx().get<Random>();
        if (!world->ctx().get<SpawnClock>().populatedChunks.insert(key).second ||
            !world->ctx().get<Level>().rule("domobspawning") || random.between(0, 1) >= 0.1) {
            return;
        }
        const int x = chunkX * 16 + random.below(16);
        const int z = chunkZ * 16 + random.below(16);
        // A distant terrain request must not activate thousands of animals.
        // Keep only the selected spawn sites until a player approaches.
        bool nearby = false;
        world->ctx().get<Level>().eachPlayer([&](const Session* player) {
            const auto at = blockAt(player->X(), 0, player->Z());
            nearby |= std::abs((at.x >> 4) - chunkX) <= animalRadius &&
                      std::abs((at.z >> 4) - chunkZ) <= animalRadius;
        });
        if (nearby)
            pack("creature", {x, 0, z}, true);
        else
            world->ctx().get<SpawnClock>().pendingAnimals.emplace(key, std::pair{x, z});
    }

    NaturalSpawner::Census NaturalSpawner::census() const {
        const auto& level = world->ctx().get<Level>();
        Census out;
        eachOf(*world, world->ctx().get<Roster>().actors, [&](entt::entity actor) {
            const auto& at = world->get<Position>(actor);
            if (world->any_of<Dying, Projectile, FishingHook>(actor) || !level.loaded(at.x, at.z)) {
                return;
            }
            const uint32_t flags = world->get<Definition>(actor).def->flags;
            ++(flags & mobflag::Hostile   ? out.monsters
               : flags & mobflag::Aquatic ? out.fish
               : flags & mobflag::Fly     ? out.flyers
                                          : out.animals);
        });
        return out;
    }

    void NaturalSpawner::spawnAroundPlayers() const {
        const auto& level = world->ctx().get<Level>();
        const auto players = level.players();
        if (!level.rule("domobspawning") || players.empty()) {
            return;
        }
        auto& pending = world->ctx().get<SpawnClock>().pendingAnimals;
        for (const Session* player : players) {
            if (pending.empty())
                break;
            const auto at = blockAt(player->X(), 0, player->Z());
            // Bound work per player after a teleport. Erase before spawning
            // so overlapping simulation areas cannot duplicate a herd.
            int remaining = 8;
            for (int dx = -animalRadius; dx <= animalRadius && remaining; ++dx)
                for (int dz = -animalRadius; dz <= animalRadius && remaining; ++dz) {
                    const auto key = PopulationKey((at.x >> 4) + dx, (at.z >> 4) + dz);
                    const auto found = pending.find(key);
                    if (found == pending.end())
                        continue;
                    const auto [x, z] = found->second;
                    if (!level.loaded(x, z))
                        continue;
                    pending.erase(found);
                    pack("creature", {x, 0, z}, true);
                    --remaining;
                }
        }
        const auto counted = census();
        for (const Session* player : players) {
            if (!player->Spectator()) {
                spawnAround(*player, counted, static_cast<int>(players.size()));
            }
        }
    }

    void NaturalSpawner::spawnMonsters(int x, int z, int surface) const {
        const auto& level = world->ctx().get<Level>();
        auto& random = world->ctx().get<Random>();
        const int ground = openGround(level, x, z);
        int y = ground;
        const int floor = level.server.config.Beta() ? 0 : kMinY;
        if (random.oneIn(3)) {
            y = floor + 8 + random.below(std::max(1, surface - floor - 8));
            while (y > floor + 1 && !BlockSolid(level.block(x, y - 1, z))) {
                --y;
            }
            if (BlockSolid(level.block(x, y, z)) || BlockSolid(level.block(x, y + 1, z))) {
                y = ground;
            }
        }
        // The rules of Bedrock worlds measure the light themselves.
        const auto& config = level.server.config;
        const bool measured = !config.Beta() && config.generator != "java";
        if (y > floor && (measured || level.dark(x, y, z)) && !BlockLiquid(level.block(x, y - 1, z))) {
            pack("monster", {x, y, z}, false);
        }
    }

    void NaturalSpawner::spawnAround(const Session& player, const Census& census, int players) const {
        const auto& level = world->ctx().get<Level>();
        auto& random = world->ctx().get<Random>();
        const double angle = random.between(0, 2 * std::numbers::pi);
        const auto& config = level.server.config;
        const int limit = config.Beta() || config.generator == "java" ? 104 : spawnDistance::outer(config.tickDistance);
        const double distance = 24 + random.below(limit - 24);
        const auto at =
            blockAt(player.X() + std::cos(angle) * distance, 0, player.Z() + std::sin(angle) * distance);
        const int surface = level.surfaceY(at.x, at.z);
        if (surface <= kMinY) {
            return;
        }
        const bool byRules = level.blocks().Backend().BedrockSpawns() != nullptr;
        const int monsterLimit = level.server.config.Beta() ? 70 : 40;
        const bool monsters = level.difficulty() > 0 && census.monsters < monsterLimit * players;
        if (monsters) {
            spawnMonsters(at.x, at.z, surface);
        }
        if (census.fish < 5 * players && random.oneIn(4)) {
            pack("water_creature", {at.x, surface, at.z}, false);
        }
        if (byRules && monsters && random.oneIn(8)) {
            pack("water_monster", {at.x, surface - 2, at.z}, false);
        }
        if ((byRules || level.server.config.Beta()) && census.animals < 10 * players && random.oneIn(8)) {
            pack("creature", {at.x, openGround(level, at.x, at.z), at.z}, false);
        }
        if (census.flyers < 8 * players && random.oneIn(8) && (!level.day() || byRules)) {
            pack("ambient", {at.x, surface, at.z}, false);
        }
    }
}

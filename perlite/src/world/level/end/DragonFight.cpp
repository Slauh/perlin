// The ender dragon fight. The rules follow the game's: the podium is built where the island's
// surface is at (0, 0), the dragon appears above it the first time a player is in the End, a
// gateway opens and the exit portal lights when it dies (with the egg on top the first time), and
// four crystals on the exit portal's rim start a respawn that rebuilds the pillars.
#include "world/level/end/DragonFight.hpp"

#include "network/session/Session.hpp"
#include "server/level/ActorSurroundings.hpp"
#include "world/actor/ActorManager.hpp"
#include "world/actor/BlockShape.hpp"
#include "world/actor/access/Level.hpp"
#include "world/actor/combat/Blasts.hpp"
#include "world/actor/component/Components.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/block/Blocks.hpp"
#include "world/level/chunk/ChunkManager.hpp"
#include "world/level/end/EndGen.hpp"
#include "world/level/end/EndFightRules.hpp"
#include "world/level/end/EndIsland.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <sstream>

namespace perlin::server {
    namespace fs = std::filesystem;
    namespace {
        uint16_t B(const char* name) {
            return BlockCatalog::Instance().DefaultBlock(name);
        }
        std::string NameOf(uint16_t id) {
            return BlockRegistry::Instance().Name(id);
        }
        constexpr int rim[4][2] = {{3, 0}, {-3, 0}, {0, 3}, {0, -3}};
        constexpr double kEye = 1.62;

        bool outerGateway(const theend::GatewayPoint& gate) {
            return std::abs(gate[0]) > 512 || std::abs(gate[2]) > 512;
        }

        auto landingSpot(ChunkManager& world, theend::GatewayPoint center, int radius, bool stone, bool elevated = false) {
            const ChunkColumn* column = nullptr;
            int cx = 0, cz = 0;
            return theend::GatewaySpot(center, radius, stone, [&](int x, int y, int z) {
                using enum theend::Ground;
                if (!column || cx != (x >> 4) || cz != (z >> 4)) {
                    cx = x >> 4;
                    cz = z >> 4;
                    column = world.Column(cx, cz);
                }
                if (!column)
                    return Air;
                const auto id = column->Get(x & 15, y, z & 15);
                if (id == BlockRegistry::kAir)
                    return Air;
                if (BlockLiquid(id))
                    return Liquid;
                if (BlockHarmful(id))
                    return Hazard;
                const auto& name = BlockRegistry::Instance().Name(id);
                if (name == "minecraft:end_stone")
                    return Stone;
                if (name == "minecraft:bedrock")
                    return Bedrock;
                if (name == "minecraft:end_gateway")
                    return Gateway;
                return BlockSolid(id) ? Solid : Plant;
            }, elevated);
        }

        entt::handle placeCrystal(ActorManager& actors, const theend::Spike& pillar) {
            return actors.Spawn().crystal(pillar.x + 0.5, pillar.height + 1, pillar.z + 0.5, true);
        }
    }

    void DragonFight::Load(const std::string& dir) {
        directory = dir;
        gatewayTerrain.reset();
        trips.clear();
        gatewayExits.clear();
        crystalGone.assign(10, false);
        loaded = true;
        if (dir.empty())
            return;
        std::ifstream in(fs::path(dir) / "dragon.txt");
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream words(line);
            std::string key;
            words >> key;
            if (key == "killed")
                words >> killed;
            else if (key == "previously_killed")
                words >> previouslyKilled;
            else if (key == "portal_y")
                words >> portalY;
            else if (key == "portal_active")
                words >> podiumActive;
            else if (key == "rim") {
                words >> rimMask;
                rimMask &= 15;
                restoreRim = rimMask != 0;
            } else if (key == "gateways")
                words >> gatewaysOpened;
            else if (key == "crystal_gone") {
                int i;
                while (words >> i)
                    if (i >= 0 && i < 10)
                        crystalGone[static_cast<size_t>(i)] = true;
            } else if (key == "gateway") {
                std::array<int, 3> from{}, to{};
                if (words >> from[0] >> from[1] >> from[2] >> to[0] >> to[1] >> to[2])
                    gatewayExits[from] = to;
            } else if (key == "credits") {
                std::string name;
                std::getline(words >> std::ws, name);
                if (!name.empty())
                    creditsSeen.insert(name);
            }
        }
        loaded = true;
    }

    void DragonFight::Save() const {
        if (directory.empty())
            return;
        const fs::path path = fs::path(directory) / "dragon.txt";
        std::ofstream out(path.string() + ".tmp", std::ios::trunc);
        out << "killed " << killed << '\n'
            << "previously_killed " << previouslyKilled << '\n'
            << "portal_y " << portalY << '\n'
            << "portal_active " << podiumActive << '\n'
            << "rim " << rimMask << '\n'
            << "gateways " << gatewaysOpened << '\n'
            << "crystal_gone";
        for (size_t i = 0; i < crystalGone.size(); i++)
            if (crystalGone[i])
                out << ' ' << i;
        out << '\n';
        for (const auto& [from, to] : gatewayExits)
            out << "gateway " << from[0] << ' ' << from[1] << ' ' << from[2] << ' ' << to[0] << ' ' << to[1]
                << ' ' << to[2] << '\n';
        for (const std::string& name : creditsSeen)
            out << "credits " << name << '\n';
        out.close();
        std::error_code ec;
        fs::rename(path.string() + ".tmp", path, ec);
    }

    int DragonFight::Top(int x, int z) const {
        ChunkManager* end = server.dimensions.Loaded(kEnd);
        if (!end || !end->Peek({x >> 4, z >> 4}))
            return 64;
        for (int y = 255; y >= 0; y--)
            if (BlockSolid(end->GetBlock(x, y, z)))
                return y + 1;
        return 0;
    }

    bool DragonFight::ChunksReady(int x0, int z0, int x1, int z1, bool priority) {
        ChunkManager& end = server.dimensions.World(kEnd);
        bool ready = true;
        for (int cx = x0 >> 4; cx <= x1 >> 4; cx++)
            for (int cz = z0 >> 4; cz <= z1 >> 4; cz++)
                if (!end.Peek({cx, cz})) {
                    end.Request({cx, cz}, priority);
                    ready = false;
                }
        return ready;
    }

    std::array<double, 3> DragonFight::Node(int index) {
        if (nodes.empty()) {
            // As the game's dragon path finder lays them out: x and z from the ring's angle, y a little
            // above the ground there (the middle ring higher).
            for (int i = 0; i < 24; i++) {
                int x, z, lift = 5;
                if (i < 12) {
                    const double a = 2.0 * (-std::numbers::pi + 0.2617994 * i);
                    x = static_cast<int>(std::floor(60.0 * std::cos(a)));
                    z = static_cast<int>(std::floor(60.0 * std::sin(a)));
                } else if (i < 20) {
                    const double a = 2.0 * (-std::numbers::pi + 0.3926991 * (i - 12));
                    x = static_cast<int>(std::floor(40.0 * std::cos(a)));
                    z = static_cast<int>(std::floor(40.0 * std::sin(a)));
                    lift += 10;
                } else {
                    const double a = 2.0 * (-std::numbers::pi + 0.7853982 * (i - 20));
                    x = static_cast<int>(std::floor(20.0 * std::cos(a)));
                    z = static_cast<int>(std::floor(20.0 * std::sin(a)));
                }
                const int y = std::max(10, Top(x, z) + lift);
                nodes.push_back({x + 0.5, static_cast<double>(y), z + 0.5});
            }
        }
        return nodes[static_cast<size_t>(std::clamp(index, 0, 23))];
    }

    int DragonFight::NearestNode(double x, double y, double z) {
        int best = 0;
        double bestD = 1e300;
        for (int i = 0; i < 24; i++) {
            const auto n = Node(i);
            const double d = (n[0] - x) * (n[0] - x) + (n[1] - y) * (n[1] - y) + (n[2] - z) * (n[2] - z);
            if (d < bestD) {
                bestD = d;
                best = i;
            }
        }
        return best;
    }

    std::vector<std::array<int, 3>> DragonFight::Anchors() const {
        std::vector<std::array<int, 3>> out{{0, 0, 9}};
        for (const Trip& t : trips) {
            if (t.stage != 0)
                out.push_back({t.ex >> 4, t.ez >> 4, t.stage == 2 ? 4 : 3});
        }
        return out;
    }

    int DragonFight::CrystalsAlive() const {
        int n = 0;
        ActorManager& mobs = server.actors.In(kEnd);
        for (const auto& [pillar, id] : pillarCrystal) {
            const auto crystal = mobs.Find(id);
            n += crystal && !crystal.all_of<actor::Dying>();
        }
        return n;
    }

    std::vector<uint64_t> DragonFight::PillarCrystals() const {
        std::vector<uint64_t> out;
        for (const auto& [pillar, id] : pillarCrystal)
            out.push_back(id);
        return out;
    }

    void DragonFight::OnChunkReady(int chunkX, int chunkZ) {
        if (!loaded)
            return;
        const auto& spikes = theend::Spikes(server.config.seed);
        ActorManager& mobs = server.actors.In(kEnd);
        for (size_t i = 0; i < spikes.size(); i++) {
            const theend::Spike& s = spikes[i];
            if ((s.x >> 4) != chunkX || (s.z >> 4) != chunkZ || crystalGone[i])
                continue;
            if (const auto it = pillarCrystal.find(static_cast<int>(i));
                it != pillarCrystal.end() && mobs.Find(it->second))
                continue;
            // Only on a pillar that still has its bedrock top (a crystal placed on a broken pillar
            // would float).
            if (NameOf(server.dimensions.BlockAt({kEnd, s.x, s.height, s.z})) != "minecraft:bedrock")
                continue;
            pillarCrystal[static_cast<int>(i)] = placeCrystal(mobs, s).get<actor::ActorId>().value;
            if (server.dimensions.BlockAt({kEnd, s.x, s.height + 1, s.z}) == BlockRegistry::kAir)
                server.blocks.Write({kEnd, s.x, s.height + 1, s.z}, B("minecraft:fire"));
        }
    }

    void DragonFight::CrystalDestroyed(uint64_t id) {
        for (auto it = pillarCrystal.begin(); it != pillarCrystal.end(); ++it)
            if (it->second == id) {
                crystalGone[static_cast<size_t>(it->first)] = true;
                pillarCrystal.erase(it);
                Save();
                break;
            }
        for (size_t i = 0; i < rimIds.size(); ++i) {
            if (rimIds[i] != id)
                continue;
            rimIds[i] = 0;
            rimMask &= ~(1u << i);
            if (respawnTicks >= 0) {
                ClearRitual();
                PlacePodium(true);
            }
            Save();
            break;
        }
    }

    void DragonFight::ClearRitual() {
        auto& mobs = server.actors.In(kEnd);
        for (const auto& [index, id] : pillarCrystal)
            if (const auto crystal = mobs.Find(id)) {
                crystal.remove<actor::Beam>();
                crystal.get<actor::EndCrystal>().protectedByRitual = false;
            }
        for (const auto id : respawnCrystals)
            if (const auto crystal = mobs.Find(id))
                crystal.remove<actor::Beam>();
        respawnCrystals.clear();
        respawnTicks = -1;
    }

    // End crystals are outside the creature save stream. Restore by rim position, never by runtime ID.
    void DragonFight::RestoreRim() {
        auto& mobs = server.actors.In(kEnd);
        restoreRim = false;
        for (size_t i = 0; i < rimIds.size(); ++i) {
            if (!(rimMask & (1u << i)))
                continue;
            const auto crystal = mobs.Spawn().crystal(rim[i][0] + 0.5, portalY + 1, rim[i][1] + 0.5, false);
            rimIds[i] = crystal.get<actor::ActorId>().value;
        }
        if (rimMask == 15) {
            respawnCrystals.assign(rimIds.begin(), rimIds.end());
            respawnTicks = 0;
            PlacePodium(false);
        } else if (!podiumActive) {
            PlacePodium(true);
        }
    }

    void DragonFight::PlacePodium(bool active) {
        if (portalY < 0)
            return;
        const uint16_t bedrock = B("minecraft:bedrock"), endStone = B("minecraft:end_stone"),
                       portal = B("minecraft:end_portal");
        const int oy = portalY;
        for (int dx = -4; dx <= 4; dx++)
            for (int dz = -4; dz <= 4; dz++)
                for (int dy = -1; dy <= 4; dy++) {
                    const int d2 = dx * dx + dy * dy + dz * dz;
                    const bool inside = d2 < 6.25, ring = d2 < 12.25;
                    if (!inside && !ring)
                        continue;
                    uint16_t block;
                    if (dy < 0)
                        block = inside ? bedrock : endStone;
                    else if (dy > 0)
                        block = BlockRegistry::kAir;
                    else if (!inside)
                        block = bedrock;
                    else
                        block = active ? portal : BlockRegistry::kAir;
                    if (server.dimensions.BlockAt({kEnd, dx, oy + dy, dz}) != block)
                        server.blocks.Write({kEnd, dx, oy + dy, dz}, block);
                }
        for (int i = 0; i < 4; i++)
            server.blocks.Write({kEnd, 0, oy + i, 0}, bedrock);
        // Wall torches on the four sides of the pillar, as a torch placed against each side.
        static const std::array<std::pair<std::array<int, 2>, const char*>, 4> kTorches = {
            {{{0, -1}, "south"}, {{0, 1}, "north"}, {{-1, 0}, "east"}, {{1, 0}, "west"}}};
        for (const auto& [at, facing] : kTorches)
            server.blocks.Write({kEnd, at[0], oy + 2, at[1]},
                                BlockCatalog::Instance().Resolve(
                                    std::string("minecraft:torch[torch_facing_direction=") + facing + "]"));
        podiumActive = active;
    }

    void DragonFight::PlaceGateway(int x, int y, int z) {
        const uint16_t bedrock = B("minecraft:bedrock"), gateway = B("minecraft:end_gateway");
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -2; dy <= 2; dy++)
                for (int dz = -1; dz <= 1; dz++) {
                    const bool sameX = dx == 0, sameY = dy == 0, sameZ = dz == 0, edgeY = std::abs(dy) == 2;
                    uint16_t block = BlockRegistry::kAir;
                    if (sameX && sameY && sameZ)
                        block = gateway;
                    else if (sameY)
                        block = BlockRegistry::kAir;
                    else if (edgeY && sameX && sameZ)
                        block = bedrock;
                    else if ((sameX || sameZ) && !edgeY)
                        block = bedrock;
                    server.blocks.Write({kEnd, x + dx, y + dy, z + dz}, block);
                }
    }

    void DragonFight::SpawnGateway() {
        const auto& slots = theend::Gateways(server.config.seed);
        if (gatewaysOpened < 0 || gatewaysOpened >= static_cast<int>(slots.size()))
            gatewaysOpened = 0;
        const theend::GatewaySlot& g = slots[static_cast<size_t>(gatewaysOpened++)];
        server.dimensions.World(kEnd).Load({g.x >> 4, g.z >> 4});
        PlaceGateway(g.x, g.y, g.z);
        const theend::GatewayPoint gate{g.x, g.y, g.z};
        if (!gatewayExits.contains(gate)) {
            auto& trip = trips.emplace_back();
            trip.gateway = gate;
            trip.linkOnly = true;
        }
        for (Session* s : server.players.In(kEnd))
            s->PlaySoundTo("random.explode", g.x + 0.5, g.y + 0.5, g.z + 0.5, 4.0f, 1.0f);
    }

    void DragonFight::DragonKilled(uint64_t id) {
        if (id != dragon)
            return;
        for (Session* s : server.players.In(kEnd))
            HideBossBar(*s);
        barShown.clear();
        dragon = 0;
        SpawnGateway();
        PlacePodium(true);
        if (!previouslyKilled)
            server.blocks.Write({kEnd, 0, portalY + 4, 0}, B("minecraft:dragon_egg"));
        previouslyKilled = true;
        killed = true;
        Save();
    }

    void DragonFight::HideBossBar(Session& who) {
        if (!barShown.erase(who.Id()))
            return;
        who.BossBar(dragon, 2, "", 0.0f);
    }

    void DragonFight::UpdateBossBar() {
        ActorManager& mobs = server.actors.In(kEnd);
        // Clients need to know the dragon before they get its bar.
        const auto found = mobs.Find(dragon);
        const bool shown = found && found.all_of<actor::Shown>();
        const std::vector<Session*> players = server.players.In(kEnd);
        std::erase_if(barShown, [&](uint64_t id) {
            Session* s = server.players.Find(id);
            if (!s || s->DimensionId() != kEnd) {
                if (s && shown)
                    s->BossBar(dragon, 2, "", 0.0f);
                return true;
            }
            return false;
        });
        if (!shown) {
            for (Session* s : players)
                HideBossBar(*s);
            return;
        }
        const auto& points = found.get<actor::Health>();
        const float health = std::max(0.0f, points.current) / std::max(1.0f, points.max);
        for (Session* s : players) {
            // Players within 192 blocks of the island's centre see the bar.
            const bool nearby = std::hypot(s->X(), s->Z()) < 192.0;
            if (nearby && !barShown.contains(s->Id())) {
                s->BossBar(dragon, 0, "Ender Dragon", health);
                barShown.insert(s->Id());
            } else if (!nearby) {
                HideBossBar(*s);
            } else if (health != barHealth) {
                s->BossBar(dragon, 4, "Ender Dragon", health);
            }
        }
        barHealth = health;
    }

    void DragonFight::Tick() {
        if (!loaded)
            return;
        ChunkManager* end = server.dimensions.Loaded(kEnd);
        if (!end)
            return;
        tickCount++;
        TickGatewayTrips();
        if (server.players.In(kEnd).empty())
            return;
        if (portalY < 0) {
            // The podium goes where the surface is at the centre of the island.
            if (!ChunksReady(-16, -16, 15, 15))
                return;
            int y = Top(0, 0) - 1;
            while (y > 0 && NameOf(server.dimensions.BlockAt({kEnd, 0, y, 0})) == "minecraft:bedrock")
                y--;
            portalY = std::max(1, y + 1);
            nodes.clear();
            PlacePodium(killed);
            Save();
        }
        if (tickCount % 100 == 1)
            ChunksReady(-9 * 16, -9 * 16, 9 * 16 + 15, 9 * 16 + 15);
        ActorManager& mobs = server.actors.In(kEnd);
        if (restoreRim && killed) {
            if (!ChunksReady(-4, -4, 4, 4))
                return;
            RestoreRim();
        }
        if (dragon && !mobs.Find(dragon)) {
            for (Session* s : server.players.In(kEnd))
                HideBossBar(*s);
            dragon = 0;
        }
        if (!killed && !dragon && respawnTicks < 0) {
            if (!ChunksReady(-16, -16, 15, 15))
                return;
            if (const auto spawned = mobs.Spawn().dragon(0.0, 128.0, 0.0)) {
                dragon = spawned.get<actor::ActorId>().value;
                barShown.clear();
                barHealth = -1;
            }
        }
        if (respawnTicks >= 0)
            TickRespawn();
        if (tickCount % 5 == 0)
            UpdateBossBar();
    }

    bool DragonFight::UseEndCrystal(Session& by, int x, int y, int z) {
        const std::string& below = NameOf(server.dimensions.BlockAt({by.DimensionId(), x, y, z}));
        if (below != "minecraft:obsidian" && below != "minecraft:bedrock")
            return false;
        if (server.dimensions.BlockAt({by.DimensionId(), x, y + 1, z}) != BlockRegistry::kAir)
            return false;
        ActorManager& mobs = server.actors.In(by.DimensionId());
        for (const auto other : mobs.All()) {
            const auto& at = other.get<actor::Position>();
            if (other.any_of<actor::Creature, actor::EndCrystal>() && !other.all_of<actor::Dying>() &&
                std::abs(at.x - (x + 0.5)) < 1.0 && std::abs(at.z - (z + 0.5)) < 1.0 && at.y >= y &&
                at.y < y + 3)
                return false;
        }
        const auto placed = mobs.Spawn().crystal(x + 0.5, y + 1, z + 0.5, false);
        if (!by.Creative()) {
            by.Inventory().TakeHeld(1);
            by.SendHeldSlot();
        }
        // Four crystals on the exit portal's rim bring the dragon back.
        if (by.DimensionId() != kEnd || !killed || respawnTicks >= 0 || portalY < 0)
            return true;
        if (y != portalY)
            return true;
        for (size_t i = 0; i < rimIds.size(); ++i) {
            if (x != rim[i][0] || z != rim[i][1])
                continue;
            rimIds[i] = placed.get<actor::ActorId>().value;
            rimMask |= 1u << i;
            if (rimMask == 15) {
                respawnCrystals.assign(rimIds.begin(), rimIds.end());
                respawnTicks = 0;
                PlacePodium(false);
            }
            break;
        }
        Save();
        return true;
    }

    void DragonFight::TickRespawn() {
        ActorManager& mobs = server.actors.In(kEnd);
        const actor::Blasts blasts(mobs.World());
        const auto beamAll = [&](int x, int y, int z) {
            for (uint64_t id : respawnCrystals)
                if (const auto crystal = mobs.Find(id))
                    crystal.emplace_or_replace<actor::Beam>(x, y, z);
        };
        const auto growl = [&] {
            for (Session* s : server.players.In(kEnd))
                s->PlaySoundTo("mob.enderdragon.growl", 0.5, 128.0, 0.5, 4.0f, 1.0f);
        };
        using enum theend::RitualAction;
        const int t = respawnTicks++;
        const auto action = theend::ritualAction(t);
        switch (action) {
        case AimSky:
            beamAll(0, 128, 0);
            if (t == 0)
                growl();
            break;
        case Growl:
            growl();
            break;
        case Wait:
            break;
        case AimPillar:
        case Blast:
        case Build: {
            const auto index = static_cast<size_t>((t - theend::pillarStart) / 40);
            const auto& spikes = theend::Spikes(server.config.seed);
            const auto& s = spikes[index];
            if (action == AimPillar) {
                beamAll(s.x, s.height + 1, s.z);
                break;
            }
            if (!ChunksReady(s.x - 12, s.z - 12, s.x + 12, s.z + 12)) {
                respawnTicks--; // try again next tick
                break;
            }
            if (action == Blast) {
                // The pillar's old crystal goes quietly; the new one comes with the rebuilt pillar.
                if (const auto it = pillarCrystal.find(static_cast<int>(index)); it != pillarCrystal.end()) {
                    mobs.Remove(it->second);
                    pillarCrystal.erase(it);
                }
                for (int x = s.x - 10; x <= s.x + 10; x++)
                    for (int z = s.z - 10; z <= s.z + 10; z++)
                        for (int y = s.height - 10; y <= s.height + 10; y++)
                            if (y >= 0 && server.dimensions.BlockAt({kEnd, x, y, z}) != BlockRegistry::kAir)
                                server.blocks.Write({kEnd, x, y, z}, BlockRegistry::kAir);
                blasts.explode(s.x + 0.5, s.height, s.z + 0.5, 5.0f, 0, true);
                crystalGone[index] = true;
                break;
            }
            theend::PlaceSpike(s, [&](int x, int y, int z, uint16_t block) {
                if (server.dimensions.BlockAt({kEnd, x, y, z}) != block)
                    server.blocks.Write({kEnd, x, y, z}, block);
            });
            const auto crystal = placeCrystal(mobs, s);
            crystal.emplace<actor::Beam>(0, 128, 0);
            crystal.get<actor::EndCrystal>().protectedByRitual = true;
            pillarCrystal[static_cast<int>(index)] = crystal.get<actor::ActorId>().value;
            server.blocks.Write({kEnd, s.x, s.height + 1, s.z}, B("minecraft:fire"));
            crystalGone[index] = false;
            break;
        }
        case Finish: {
            const auto crystals = respawnCrystals;
            ClearRitual();
            rimMask = 0;
            rimIds.fill(0);
            for (const auto id : crystals)
                if (const auto crystal = mobs.Find(id)) {
                    const auto at = crystal.get<actor::Position>();
                    mobs.Combat().vanish(crystal);
                    blasts.queue(at.x, at.y, at.z, 6.0f, id, false);
                }
            killed = false;
            if (const auto spawned = mobs.Spawn().dragon(0.0, 128.0, 0.0)) {
                dragon = spawned.get<actor::ActorId>().value;
                barShown.clear();
                barHealth = -1;
            }
            Save();
            break;
        }
        }
    }

    bool DragonFight::FirstExit(Session& who) {
        if (!creditsSeen.insert(who.Name()).second)
            return false;
        Save();
        return true;
    }

    // An inner gateway sends players about a thousand blocks out, to the outer islands, building a
    // gateway there that leads back; the trip waits while the chunks out there generate.
    void DragonFight::EnterGateway(Session& who, int x, int y, int z) {
        // The gateway block itself (the player may stand in the block above or below it).
        std::array<int, 3> gate{x, y, z};
        bool found = false;
        for (int dy = -1; dy <= 1 && !found; dy++)
            if (NameOf(server.dimensions.BlockAt({kEnd, x, y + dy, z})) == "minecraft:end_gateway") {
                gate = {x, y + dy, z};
                found = true;
            }
        if (!found)
            return;
        for (const Trip& t : trips)
            if (t.player == who.Id())
                return;
        Trip trip;
        trip.player = who.Id();
        trip.gateway = gate;
        // A gateway that already knows its exit only waits for the chunks there.
        if (const auto exit = gatewayExits.find(gate); exit != gatewayExits.end()) {
            trip.stage = 2;
            trip.ex = exit->second[0];
            trip.ez = exit->second[2];
        }
        trips.push_back(trip);
    }

    void DragonFight::SendThrough(Session& who, const std::array<int, 3>& gate,
                                  const std::array<int, 3>& to) {
        // Saved links refer to frames. Resolve the landing against the current
        // terrain so an edited or obstructed arrival cannot bury the player.
        const bool outer = outerGateway(to);
        const auto spot = landingSpot(server.dimensions.World(kEnd), to, outer ? 16 : 48, false, outer);
        const auto [x, y, z] = spot.value_or(theend::GatewayPoint{to[0], to[1] + 2, to[2]});
        who.Teleport(x + 0.5, y + 1 + int(outer && spot.has_value()) + kEye, z + 0.5);
        for (Session* s : server.players.In(kEnd))
            s->PlaySoundTo("mob.endermen.portal", gate[0] + 0.5, gate[1] + 0.5, gate[2] + 0.5, 1.0f, 1.0f);
    }

    void DragonFight::TickGatewayTrips() {
        for (auto it = trips.begin(); it != trips.end();) {
            Trip& t = *it;
            Session* who = t.linkOnly ? nullptr : server.players.Find(t.player);
            const bool expired = std::chrono::steady_clock::now() - t.started > std::chrono::seconds(60);
            if (expired || (!t.linkOnly && (!who || who->DimensionId() != kEnd ||
                    std::hypot(who->X() - (t.gateway[0] + .5), who->Z() - (t.gateway[2] + .5)) > 2.0 ||
                    std::abs(who->Y() - kEye - t.gateway[1]) > 3.0))) {
                if (who && who->DimensionId() == kEnd)
                    who->portalCooldown = 0;
                it = trips.erase(it);
                continue;
            }
            ChunkManager& end = server.dimensions.World(kEnd);
            // Another visitor or the dragon-death job may already have linked this frame.
            if (auto known = gatewayExits.find(t.gateway); known != gatewayExits.end()) {
                if (t.linkOnly) {
                    it = trips.erase(it);
                    continue;
                }
                t.stage = 2;
                t.ex = known->second[0];
                t.ez = known->second[2];
            }
            if (t.stage == 2) {
                const auto exit = gatewayExits.find(t.gateway);
                if (exit == gatewayExits.end()) {
                    it = trips.erase(it);
                    continue;
                }
                const auto to = exit->second;
                const int reach = outerGateway(to) ? 17 : 49;
                if (!ChunksReady(to[0] - reach, to[2] - reach, to[0] + reach, to[2] + reach, true)) {
                    ++it;
                    continue;
                }
                const auto gate = t.gateway;
                it = trips.erase(it);
                SendThrough(*who, gate, to);
                continue;
            }
            if (t.stage == 0) {
                if (!gatewayTerrain)
                    gatewayTerrain.emplace(server.config.seed);
                if (!t.route)
                    t.route.emplace(t.gateway[0], t.gateway[2]);
                // Inspect unmodified density instead of requesting up to 33
                // decorated chunks. Bound the work even when crossing the void.
                if (!t.route->Advance([&](int cx, int cz) { return gatewayTerrain->HasLand(cx, cz); })) {
                    ++it;
                    continue;
                }
                t.ex = t.route->X();
                t.ez = t.route->Z();
                t.stage = 1;
            }
            // Allow 16 blocks for the stone search, 16 for the high point and
            // one more for the gateway frame across the chunk boundary.
            if (!ChunksReady(t.ex - 33, t.ez - 33, t.ex + 33, t.ez + 33, true)) {
                ++it;
                continue;
            }
            const auto spot = landingSpot(end, {t.ex, 0, t.ez}, 16, true);
            const auto [ix, iy, iz] = spot.value_or(theend::GatewayPoint{t.ex, 75, t.ez});
            if (!spot) {
                const uint16_t endStone = B("minecraft:end_stone");
                bedrock::MersenneTwister random(theend::gatewayIslandSeed(ix, iy, iz));
                theend::islandLayers(random, ix, iy, iz, [&](int x, int y, int z) {
                    server.blocks.Write({kEnd, x, y, z}, endStone);
                });
            }
            // The exit gateway: ten blocks above the tallest block within 16 of that spot.
            int tx = ix, ty = iy, tz = iz;
            for (int ddx = -16; ddx <= 16; ddx++)
                for (int ddz = -16; ddz <= 16; ddz++)
                    for (int y = 254; y > ty; y--)
                        if (BlockSolid(end.GetBlock(ix + ddx, y, iz + ddz))) {
                            tx = ix + ddx;
                            ty = y;
                            tz = iz + ddz;
                            break;
                        }
            const std::array<int, 3> exit{tx, std::min(ty + 10, 250), tz};
            PlaceGateway(exit[0], exit[1], exit[2]);
            gatewayExits[t.gateway] = exit;
            gatewayExits[exit] = t.gateway;
            Save();
            if (t.linkOnly) {
                it = trips.erase(it);
                continue;
            }
            t.stage = 2;
            ++it;
        }
    }
}

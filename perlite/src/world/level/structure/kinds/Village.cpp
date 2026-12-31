#include "world/level/structure/kinds/BastionLayout.hpp"
#include <algorithm>
#include "world/level/structure/kinds/Kinds.hpp"

#include <array>
#include <map>
#include <cstdlib>

namespace perlin::server::structure {
    namespace {
        struct Style {
            std::array<std::string_view, 2> biomes;
            std::string_view wall, roof;
        };
        // By VillageStyle.
        constexpr Style kStyles[] = {{{"plains", "meadow"}, "oak_planks", "oak_planks"},
                                     {{"desert"}, "sandstone", "cut_sandstone"},
                                     {{"savanna"}, "acacia_planks", "acacia_planks"},
                                     {{"snowy_plains"}, "spruce_planks", "spruce_planks"},
                                     {{"taiga"}, "spruce_planks", "spruce_planks"}};

        Blueprint Well() {
            Blueprint b("village_well", 7, 5, 7);
            b.Fill(1, 0, 1, 5, 0, 5, "cobblestone");
            b.Hollow(1, 1, 1, 5, 3, 5, "cobblestone", "");
            b.Fill(2, 2, 2, 4, 3, 4, "water");
            b.Fill(1, 3, 1, 5, 3, 5, "air");
            b.Mob(0, 1, 0, "minecraft:villager_v2");
            return b;
        }

        Blueprint House(std::string_view wall, std::string_view roof) {
            Blueprint b("village_house", 7, 7, 7);
            b.Hollow(0, 0, 0, 6, 4, 6, wall);
            b.Fill(3, 1, 0, 3, 2, 0, "air");
            b.Set(0, 2, 3, "glass");
            b.Set(6, 2, 3, "glass");
            for (int h = 0; h < 3; ++h) {
                b.Fill(h, 4 + h, 0, 6 - h, 4 + h, 6, roof);
            }
            b.Set(1, 1, 1, "crafting_table");
            b.Set(5, 1, 5, "torch[torch_facing_direction=top]");
            b.Chest(5, 1, 1, "south", "chests/village/village_plains_house");
            b.Mob(3, 1, 3, "minecraft:villager_v2");
            for (int x = 0; x < 7; ++x) {
                for (int z = 0; z < 7; ++z) {
                    b.Support(x, z);
                }
            }
            return b;
        }
    }

    void BuildVillage(Start& start, VillageStyle villageStyle) {
        const int x = start.CenterX(), z = start.CenterZ();

        const Style& style = kStyles[static_cast<size_t>(villageStyle)];
        if (start.world.bedrockProfile) {
            // The corner column supplies the preliminary height for the entire biome test.
            const int y = start.world.ground(x - 8, z - 8) - 1;
            if (!start.world.BiomeIn(x, y, z, {style.biomes[0], style.biomes[1]}))
                return;
            for (int bx : {x - 2, x + 2})
                for (int bz : {z - 2, z + 2})
                    for (int by : {y - 2, y + 2})
                        if (!start.world.BiomeIn(
                                bx, std::clamp(by, start.world.minY, start.world.maxY), bz,
                                {"plains", "meadow", "savanna", "desert", "snowy_plains", "taiga"}))
                            return;
        } else if (!start.CenterIn({style.biomes[0], style.biomes[1]})) {
            return;
        }
        constexpr const char* names[] = {"plains", "desert", "savanna", "snowy", "taiga"};
        const std::string name = names[static_cast<size_t>(villageStyle)];
        const auto base = "village/" + name + "/";
        const auto region = [](int c) {
            return c / 34 - (c % 34 < 0);
        };
        bedrock::MersenneTwister layout(bedrock::RegionSeed(
            static_cast<uint32_t>(start.world.seed), region(start.chunkX), region(start.chunkZ), 10387312));
        layout.Skip(4);
        const int rotation = layout.NextInt(4);
        const bool abandoned = layout.NextFloat() < 0.02f && start.world.bedrockProfile;
        const auto modelFor = [&](const std::string& path, std::vector<Joint>* joints) {
            auto model = ConnectedModel(start.world, path, false, joints);
            if (model && abandoned)
                model->AbandonVillage();
            return model;
        };
        std::vector<Joint> exits;
        const auto place = [&](const std::string& path, std::shared_ptr<const Blueprint> fallback, int cx,
                               int cz, int turn) {
            std::shared_ptr<const Blueprint> model =
                path.empty() ? fallback : modelFor(path, start.pieces.empty() ? &exits : nullptr);
            if (!model) {
                model = std::move(fallback);
                turn = 0;
            }
            const auto [dx, dz] = Turned(turn, model->sizeX / 2, model->sizeZ / 2);
            if (start.pieces.empty() && start.world.bedrockProfile) {
                cx = start.chunkX * 16 + dx;
                cz = start.chunkZ * 16 + dz;
            }
            int floor = start.world.ground(cx, cz) - 1;
            if (start.world.villageFloor && !start.levelsGround) {
                int low = start.world.maxY;
                floor = start.world.minY;
                for (int u = 0; u < model->sizeX; ++u)
                    for (int v = 0; v < model->sizeZ; ++v) {
                        const auto [rx, rz] = Turned(turn, u, v);
                        const int y = start.world.villageFloor(cx - dx + rx, cz - dz + rz);
                        low = std::min(low, y);
                        floor = std::max(floor, y);
                        if (low <= start.world.minY || floor - low > 4)
                            return;
                    }
            }
            // Grade an open square around its middle column. Enclosed houses
            // still stand above the highest column under their full footprint.
            if (start.pieces.empty() && start.world.villageFloor && start.levelsGround) {
                const auto [sx, sz] = Turned(turn, model->sizeX - 1, model->sizeZ - 1);
                floor = start.world.villageFloor(cx - dx + std::min(0, sx) + (std::abs(sx) + 1) / 2,
                                                 cz - dz + std::min(0, sz) + (std::abs(sz) + 1) / 2);
            }
            if (!start.pieces.empty() && std::abs(floor - start.pieces.front().box.y0) > 8)
                return;
            const auto [tx, tz] = Turned(turn, model->sizeX - 1, model->sizeZ - 1);
            if (start.world.bedrockProfile &&
                start.Clashes({cx - dx + std::min(0, tx), start.world.minY, cz - dz + std::min(0, tz),
                               cx - dx + std::max(0, tx), start.world.maxY, cz - dz + std::max(0, tz)}))
                return;
            start.Add(std::move(model), turn, cx - dx, floor, cz - dz);
        };
        const int variants = name == "taiga" ? 2 : name == "savanna" || name == "plains" ? 4 : 3;
        const int variant = layout.NextInt(variants);
        const auto centerName = name == "plains" && variant == 0
                                    ? "plains_fountain_01"
                                    : name + "_meeting_point_" + std::to_string(variant + (name != "plains"));
        const auto town = base + "town_centers/" + centerName;
        place(town, std::make_shared<const Blueprint>(Well()), x, z, rotation);
        if (start.pieces.empty())
            return;
        if (start.world.bedrockProfile && !exits.empty()) {
            struct Template {
                std::shared_ptr<const Blueprint> model;
                std::vector<Joint> joints;
            };
            static constexpr std::pair<std::string_view, std::string_view> files[] = {
#include "VillagePools.inc"
            };
            std::vector<std::string_view> streets, houses, ends;
            for (auto [styleName, path] : files) {
                if (styleName != name)
                    continue;
                auto& pool = path.starts_with("houses/")    ? houses
                             : path.starts_with("streets/") ? streets
                                                            : ends;
                // Smaller dwellings and straight streets are more common.
                const int weight = path.contains("_small_house_") || path.contains("/straight_") ? 3 : 1;
                pool.insert(pool.end(), weight, path);
            }
            if (ends.empty())
                for (auto [styleName, path] : files)
                    if (styleName == "plains" && path.starts_with("terminators/"))
                        ends.push_back(path);
            std::map<std::string_view, Template> cache;
            const auto load = [&](std::string_view path) -> const Template& {
                auto [it, fresh] = cache.try_emplace(path);
                if (fresh) {
                    const auto prefix =
                        path.starts_with("common/") ? "village/"
                        : (path.starts_with("terminators/") && (name == "snowy" || name == "taiga"))
                            ? "village/plains/"
                            : base;
                    it->second.model = modelFor(prefix + std::string(path), &it->second.joints);
                }
                return it->second;
            };
            const auto shuffle = [&](auto& choices) {
                for (int i = 1; i < static_cast<int>(choices.size()); ++i)
                    std::swap(choices[i], choices[layout.NextInt(i + 1)]);
            };
            const auto surface = [&](int u, int v) {
                return start.world.villageFloor ? start.world.villageFloor(u, v)
                                                : start.world.ground(u, v) - 1;
            };
            const int originX = start.chunkX * 16, originZ = start.chunkZ * 16;
            const auto expand = [&](auto&& recurse, size_t parent, std::vector<Joint> ports,
                                    int depth) -> void {
                shuffle(ports);
                const auto& piece = start.pieces[parent];
                const int ox = piece.x, oz = piece.z, turn = piece.turns;
                const Box bounds = piece.box;
                const bool onStreet = piece.blueprint->name.contains("/streets/");
                std::vector<Box> attachments;
                for (const auto& exit : ports) {
                    const auto& targetName = exit.target.empty() ? exit.name : exit.target;
                    const bool road = targetName == "street" && exit.pool.ends_with("/streets");
                    const bool home = targetName == "building_entrance" && exit.pool.ends_with("/houses");
                    if (start.pieces.size() >= 256)
                        return;
                    const auto [du, dv] = Turned(turn, exit.x, exit.z);
                    if (exit.facing >= 4 && depth < 6) {
                        std::string_view path;
                        if (exit.pool.ends_with("/decor")) {
                            if (abandoned || layout.NextInt(3) != 0)
                                continue;
                            constexpr std::string_view lamps[] = {"plains_lamp_1", "desert_lamp_1",
                                                                  "savanna_lamp_post_01",
                                                                  "snowy_lamp_post_01", "taiga_lamp_post_1"};
                            path = lamps[static_cast<size_t>(villageStyle)];
                        } else if (exit.pool.ends_with("/well_bottoms")) {
                            path = "common/well_bottom";
                        } else if (exit.pool.ends_with("/cats") && !abandoned) {
                            path = "common/animals/cat";
                        } else if (exit.pool.ends_with("/sheep")) {
                            path = "common/animals/sheep_1";
                        } else if (exit.pool.ends_with("/animals") ||
                                   exit.pool.ends_with("/butcher_animals")) {
                            constexpr std::string_view animals[] = {
                                "common/animals/cows_1", "common/animals/pigs_1", "common/animals/sheep_1",
                                "common/animals/horses_1", "common/animals/horses_2"};
                            path = animals[layout.NextInt(exit.pool.ends_with("/animals") ? 5 : 3)];
                        } else {
                            continue;
                        }
                        const auto& child = load(path);
                        if (!child.model)
                            continue;
                        const auto& target = exit.target.empty() ? exit.name : exit.target;
                        for (const auto& joint : child.joints) {
                            if (joint.facing != (exit.facing ^ 1) || joint.name != target)
                                continue;
                            const auto [jx, jz] = Turned(turn, joint.x, joint.z);
                            const int ax = ox + du - jx, az = oz + dv - jz;
                            const int bottom = onStreet ? surface(ox + du, oz + dv) : bounds.y0;
                            const int ay = bottom + exit.y - joint.y + (exit.facing == 4 ? 1 : -1);
                            Piece part(child.model, turn, ax, ay, az);
                            if (part.box.y0 < start.world.minY || part.box.y1 > start.world.maxY ||
                                std::ranges::any_of(attachments, [&](const Box& other) {
                                    return part.box.Intersects(other);
                                }))
                                continue;
                            attachments.push_back(part.box);
                            start.Add(child.model, turn, ax, ay, az);
                            start.pieces.back().attachment = true;
                            break;
                        }
                        continue;
                    }
                    if (!(road || home) || exit.facing >= 4 || (home && depth >= 6))
                        continue;
                    const int face = (turn + exit.facing) % 4;
                    const auto [dx, dz] = Turned(face, 0, -1);
                    const int tx = ox + du + dx, tz = oz + dv + dz;
                    const bool inside =
                        tx >= bounds.x0 && tx <= bounds.x1 && tz >= bounds.z0 && tz <= bounds.z1;
                    const int ground = surface(ox + du, oz + dv);
                    if (ground <= start.world.minY)
                        continue;
                    auto choices = home ? houses : depth < 6 ? streets : ends;
                    shuffle(choices);
                    const auto tryJoin = [&]() {
                        for (auto path : choices) {
                            const auto& child = load(path);
                            if (!child.model)
                                continue;
                            const auto& b = *child.model;
                            std::array<int, 4> rotations{1, 2, 3, 0};
                            shuffle(rotations);
                            for (int rot : rotations) {
                                auto joints = child.joints;
                                shuffle(joints);
                                for (const auto& joint : joints) {
                                    if (joint.name != targetName || joint.facing >= 4 ||
                                        (joint.facing + rot) % 4 != (face + 2) % 4)
                                        continue;
                                    const auto [jx, jz] = Turned(rot, joint.x, joint.z);
                                    const int ax = tx - jx, az = tz - jz;
                                    const auto [sx, sz] = Turned(rot, b.sizeX - 1, b.sizeZ - 1);
                                    const int x0 = ax + std::min(0, sx), x1 = ax + std::max(0, sx);
                                    const int z0 = az + std::min(0, sz), z1 = az + std::max(0, sz);
                                    if (x0 < originX - 80 || x1 > originX + 80 || z0 < originZ - 80 ||
                                        z1 > originZ + 80)
                                        continue;
                                    if (inside && (x0 < bounds.x0 || x1 > bounds.x1 || z0 < bounds.z0 ||
                                                   z1 > bounds.z1))
                                        continue;
                                    bool blocked = false;
                                    for (size_t i = 0; i < start.pieces.size(); ++i) {
                                        if (inside && i == parent) {
                                            // The reserved lot can contain a bend or a crop row.
                                            // Only the unoccupied portion may receive a house.
                                            const auto& host = *start.pieces[parent].blueprint;
                                            for (int x = x0; x <= x1 && !blocked; ++x)
                                                for (int z = z0; z <= z1; ++z) {
                                                    const auto [u, v] = Turned(-turn, x - ox, z - oz);
                                                    if (host.At(u, 0, v)) {
                                                        blocked = true;
                                                        break;
                                                    }
                                                }
                                            if (blocked)
                                                break;
                                            continue;
                                        }
                                        const auto& other = start.pieces[i].box;
                                        if (other.x0 <= x1 && other.x1 >= x0 && other.z0 <= z1 &&
                                            other.z1 >= z0) {
                                            blocked = true;
                                            break;
                                        }
                                    }
                                    if (blocked)
                                        continue;
                                    int y = ground + exit.y - joint.y;
                                    // With terrain grading, keep the joining step at the road's height.
                                    // Without it, require a naturally supported foundation.
                                    if (!start.levelsGround) {
                                        int low = start.world.maxY, high = start.world.minY;
                                        for (int u = 0; u < b.sizeX && !blocked; ++u)
                                            for (int v = 0; v < b.sizeZ; ++v) {
                                                if (road && !b.At(u, 0, v))
                                                    continue;
                                                const auto [rx, rz] = Turned(rot, u, v);
                                                const int h = surface(ax + rx, az + rz);
                                                low = std::min(low, h);
                                                high = std::max(high, h);
                                                if (low <= start.world.minY || high - low > (road ? 7 : 4)) {
                                                    blocked = true;
                                                    break;
                                                }
                                            }
                                        if (blocked || high < low)
                                            continue;
                                        if (home)
                                            y = std::max(high, y);
                                        if ((home && (y - low > 4 || std::abs(y - ground) > 2)) ||
                                            std::max(high, y) + b.sizeY - 1 > start.world.maxY)
                                            continue;
                                    }
                                    const auto index = start.pieces.size();
                                    start.Add(child.model, rot, ax, y, az);
                                    if (index == start.pieces.size())
                                        continue;
                                    if (depth < 6)
                                        recurse(recurse, index, child.joints, depth + 1);
                                    return;
                                }
                            }
                        }
                    };
                    const auto before = start.pieces.size();
                    tryJoin();
                    if (road && depth < 6 && before == start.pieces.size()) {
                        choices = ends;
                        shuffle(choices);
                        tryJoin();
                    }
                }
            };
            expand(expand, 0, std::move(exits), 0);
            return;
        }
        const auto house = std::make_shared<const Blueprint>(House(style.wall, style.roof));
        const int houses = 4 + start.random.NextInt(3);
        for (int i = 0; i < houses; ++i) {
            const int hx = x + (i % 2 ? 10 : -17), hz = z - 17 + (i / 2) * 13;
            const int number =
                start.world.bedrockProfile ? 1 + start.random.NextInt(name == "taiga" ? 5 : 8) : 1;
            place(base + "houses/" + name + "_small_house_" + std::to_string(number), house, hx + 3, hz + 3,
                  i % 2 ? 1 : 3);
        }
    }
}

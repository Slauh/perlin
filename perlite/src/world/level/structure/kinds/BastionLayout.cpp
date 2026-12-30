#include "world/level/structure/kinds/BastionLayout.hpp"
#include <algorithm>
#include <array>
#include <map>

namespace perlin::server::structure {
    namespace {
        struct Model {
            std::shared_ptr<Blueprint> blocks;
            std::vector<Joint> joints;
            std::vector<Brick> bricks;
        };
        struct Task {
            const Model* model;
            int depth;
            size_t space;
        };
        struct Space {
            Box bounds;
            std::vector<Box> used;

            bool Contains(int x, int y, int z) const {
                return x >= bounds.x0 && y >= bounds.y0 && z >= bounds.z0 &&
                       x <= bounds.x1 && y <= bounds.y1 && z <= bounds.z1;
            }
            bool Fits(Box box) const {
                return Contains(box.x0, box.y0, box.z0) && Contains(box.x1, box.y1, box.z1) &&
                       std::ranges::none_of(used, [&](Box other) { return other.Intersects(box); });
            }
        };

        int Facing(int face, int turn) {
            return face >= 4 ? face : (face + turn) & 3;
        }

        template<class List> void ShufflePool(List& list, bedrock::MersenneTwister& rng) {
            for (int i = 1; i < static_cast<int>(list.size()); ++i)
                std::swap(list[i], list[rng.NextInt(i + 1)]);
        }
    }

    bool AssembleBastion(Start& start) {
        static constexpr std::pair<std::string_view, std::string_view> pools[] = {
#include "BastionPools.inc"
        };
        const auto region = [](int v) { return v / 30 - (v % 30 < 0); };
        bedrock::MersenneTwister rng(bedrock::RegionSeed(static_cast<uint32_t>(start.world.seed),
            region(start.chunkX), region(start.chunkZ), 30084232));
        rng.Skip(3);
        const int rotation = rng.NextInt(4);
        constexpr std::string_view roots[] = {"bridge/starting_pieces/entrance_base", "treasure/big_air_full",
                                              "hoglin_stable/air_base", "units/air_base"};
        std::map<std::string_view, Model> models;
        const auto load = [&](std::string_view name) -> const Model& {
            auto [it, fresh] = models.try_emplace(name);
            auto& model = it->second;
            if (fresh) {
                model.blocks = ConnectedModel(start.world, "bastion/" + std::string(name), true, &model.joints, &model.bricks);
                if (model.blocks)
                    for (const auto& port : model.joints)
                        if (port.pool.starts_with("bastion/mobs/"))
                            model.blocks->Mob(port.x, port.y, port.z,
                                port.pool.ends_with("/hoglin") ? "minecraft:hoglin" : "minecraft:piglin");
            }
            return model;
        };
        const auto add = [&](const Model& model, int turn, int x, int y, int z) {
            if (model.bricks.empty()) {
                start.Add(model.blocks, turn, x, y, z);
                return;
            }
            // Each target chunk consumes its own stream in template order. Repeated
            // placements of a cached template must never modify one another.
            const auto seed = static_cast<uint32_t>(start.world.seed);
            const auto multipliers = bedrock::LargeFeatureMultipliers(seed);
            std::map<std::pair<int,int>, bedrock::MersenneTwister> streams;
            auto worn = std::make_shared<Blueprint>(*model.blocks);
            for (const auto& brick : model.bricks) {
                const auto [u,v] = Turned(turn, brick.x, brick.z);
                const int cx = (x + u) >> 4, cz = (z + v) >> 4;
                auto& random = streams.try_emplace(std::pair{cx,cz},
                    bedrock::DecorationSeed(seed, multipliers, cx, cz)).first->second;
                const float roll = random.NextFloat();
                if (!brick.chiseled && roll < .35f)
                    worn->Set(brick.x, brick.y, brick.z, "cracked_polished_blackstone_bricks");
            }
            start.Add(std::move(worn), turn, x, y, z);
        };
        const auto& root = load(roots[rng.NextInt(4)]);
        if (!root.blocks)
            return false;
        rng.Skip(1);
        add(root, rotation, start.chunkX * 16, 32, start.chunkZ * 16);
        if (start.pieces.empty())
            return false;
        const Box base = start.pieces.front().box;
        const int x = base.x0 + (base.x1 - base.x0 + 1) / 2, z = base.z0 + (base.z1 - base.z0 + 1) / 2;
        std::vector<Space> spaces{{{x - 80, start.world.minY, z - 80, x + 80,
                                    std::min(start.world.maxY, 80 + root.blocks->sizeY / 2), z + 80}, {base}}};
        std::vector<Task> tasks{{&root, 0, 0}};
        for (size_t i = 0; i < tasks.size() && tasks.size() < 512; ++i) {
            const auto [model, depth, outside] = tasks[i];
            if (depth >= 15)
                continue;
            const auto& piece = start.pieces[i];
            const auto [ox, oy, oz, turn] = std::array{piece.x, piece.y, piece.z, piece.turns};
            const size_t inside = spaces.size();
            spaces.push_back({piece.box, {}});
            auto ports = model->joints;
            ShufflePool(ports, rng);
            for (const auto& port : ports) {
                if (!port.pool.starts_with("bastion/") || tasks.size() >= 512)
                    continue;
                const std::string_view pool = std::string_view(port.pool).substr(8);
                const int face = Facing(port.facing, turn);
                const auto [dx, dz] = Turned(turn, port.x, port.z);
                const int tx = ox + dx + (face == 1) - (face == 3);
                const int ty = oy + port.y + (face == 4) - (face == 5);
                const int tz = oz + dz + (face == 2) - (face == 0);
                if (pool.starts_with("mobs/"))
                    continue;
                const auto slot = spaces[inside].Contains(tx,ty,tz) ? inside : outside;
                std::vector<std::string_view> choices;
                for (const auto& [key, path] : pools)
                    if (key == pool || (pool == "units/large_ramparts" && key == "units/ramparts"))
                        choices.push_back(path);
                ShufflePool(choices, rng);
                const auto attach = [&] {
                    for (auto path : choices) {
                        const auto& next = load(path);
                        if (!next.blocks)
                            continue;
                        std::array<int, 4> rotations{1, 2, 3, 0};
                        ShufflePool(rotations, rng);
                        for (int r : rotations) {
                            std::vector<size_t> order(next.joints.size());
                            for (size_t j = 0; j < order.size(); ++j)
                                order[j] = j;
                            ShufflePool(order, rng);
                            for (auto j : order) {
                                const auto& joint = next.joints[j];
                                if (joint.name != port.target ||
                                    Facing(joint.facing, r) != (face >= 4 ? face ^ 1 : (face + 2) % 4))
                                    continue;
                                const auto [u,v] = Turned(r, joint.x, joint.z);
                                const int px = tx - u, py = ty - joint.y, pz = tz - v;
                                const auto [sx,sz] = Turned(r, next.blocks->sizeX - 1, next.blocks->sizeZ - 1);
                                Box box{px + std::min(0,sx), py, pz + std::min(0,sz),
                                        px + std::max(0,sx), py + next.blocks->sizeY - 1, pz + std::max(0,sz)};
                                if (!spaces[slot].Fits(box))
                                    continue;
                                add(next, r, px, py, pz);
                                spaces[slot].used.push_back(box);
                                tasks.push_back({&next, depth + 1, slot});
                                return;
                            }
                        }
                    }
                };
                attach();
            }
        }
        return true;
    }
}

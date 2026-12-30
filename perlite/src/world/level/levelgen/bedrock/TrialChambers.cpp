#include "world/level/levelgen/bedrock/TrialChambers.hpp"
#include "world/level/levelgen/StructureFile.hpp"
#include "world/level/levelgen/ChunkCache.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"
#include <algorithm>
#include <deque>
#include <map>
#include <mutex>
#include <numeric>

namespace perlin::server::bedrock {
    namespace {
        struct Choice {
            int model;
            bool weather;
        };
        struct Pool {
            int start, count, backup;
        };
#include "world/level/levelgen/bedrock/TrialPools.inc"
        struct Point {
            int x, y, z;
            Point operator+(Point b) const {
                return {x + b.x, y + b.y, z + b.z};
            }
            Point operator-(Point b) const {
                return {x - b.x, y - b.y, z - b.z};
            }
            Point Rotate(int r) const {
                switch (r) {
                case 1:
                    return {-z, y, x};
                case 2:
                    return {-x, y, -z};
                case 3:
                    return {z, y, -x};
                default:
                    return *this;
                }
            }
        };
        struct Box {
            Point lo, hi;
            bool Contains(Point p) const {
                return p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y && p.z >= lo.z && p.z <= hi.z;
            }
            bool Touches(Box b) const {
                return b.lo.x <= hi.x && b.hi.x >= lo.x && b.lo.y <= hi.y && b.hi.y >= lo.y &&
                       b.lo.z <= hi.z && b.hi.z >= lo.z;
            }
        };
        constexpr Point step[] = {{0, 0, -1}, {1, 0, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
        constexpr std::string_view directions[] = {"north", "east", "south", "west", "up", "down"};
        int Direction(std::string_view d) {
            return int(std::find(std::begin(directions), std::end(directions), d) - std::begin(directions));
        }
        int Turn(int d, int r) {
            return d < 4 ? (d + r) % 4 : d;
        }
        struct Port {
            Point pos;
            int face, top, pool, priority, placement;
            bool aligned;
            std::string name, target;
        };
        struct Cell {
            Point pos;
            std::array<uint16_t, 4> ids;
        };
        struct Model {
            Point size{};
            std::vector<Port> ports;
            std::vector<Cell> cells;
            Box Bounds(Point origin, int r) const {
                auto end = origin + (size - Point{1, 1, 1}).Rotate(r);
                return {{std::min(origin.x, end.x), origin.y, std::min(origin.z, end.z)},
                        {std::max(origin.x, end.x), end.y, std::max(origin.z, end.z)}};
            }
        };
        uint16_t Material(std::string name, const nbt::Value* props, int r) {
            const auto& b = Blocks::Get();
            if (name.starts_with("minecraft:"))
                name.erase(0, 10);
            if (name == "waxed_copper_bulb[lit=true]")
                return b.IdWith("waxed_copper_bulb", {{"lit", true}});
            if (name == "cobweb")
                name = "web";
            if (name == "dead_bush")
                name = "deadbush";
            if (name == "potted_dead_bush")
                name = "flower_pot";
            if (name == "magma_block")
                name = "magma";
            if (name == "waxed_copper_block")
                name = "waxed_copper";
            if (name == "chain")
                name = "iron_chain";
            if (!props)
                return b.Id(name);
            int f = Turn(Direction(props->String("facing", "north")), r);
            if (f > 5)
                f = 0;
            constexpr int faces[] = {2, 5, 3, 4, 1, 0};
            constexpr int stairs[] = {3, 0, 2, 1};
            auto on = [&](const char* key) {
                return props->String(key) == "true";
            };
            if (name.ends_with("_stairs") && f < 4)
                return b.IdWith(name, {{"weirdo_direction", stairs[f]},
                                       {"upside_down_bit", props->String("half") == "top"}});
            if (name.ends_with("_slab"))
                return b.IdWith(name, {{"minecraft:vertical_half", props->String("type", "bottom")}});
            if (name.ends_with("_bulb"))
                return b.IdWith(name, {{"lit", on("lit")}});
            if (name == "lantern")
                return b.IdWith(name, {{"hanging", on("hanging")}});
            if (name == "ladder" || name == "barrel" || name == "dispenser" || name == "hopper")
                return b.IdWith(name, {{"facing_direction", faces[f]}});
            if (name == "chest" || name == "vault" || name == "decorated_pot")
                return b.IdWith(name, {{"minecraft:cardinal_direction", std::string(directions[f])}});
            if (name == "bone_block" || name.ends_with("_log") || name.ends_with("_wood") ||
                name == "iron_chain") {
                auto axis = props->String("axis", "y");
                if ((r & 1) && axis != "y")
                    axis = axis == "x" ? "z" : "x";
                return b.IdWith(name, {{"pillar_axis", axis}});
            }
            if (name.ends_with("_bed"))
                return b.IdWith(
                    "bed", {{"direction", (f + 2) % 4}, {"head_piece_bit", props->String("part") == "head"}});
            if (name.ends_with("_trapdoor") && f < 4)
                return b.IdWith(name, {{"direction", stairs[f] ^ 1},
                                       {"open_bit", on("open")},
                                       {"upside_down_bit", props->String("half") == "top"}});
            return b.Id(name);
        }
        Model ReadModel(const std::string& dir, int index) {
            nbt::Value root;
            if (!LoadStructure(dir, std::string(templateNames[index]) + ".nbt", root))
                return {};
            auto size = root.Find("size"), palette = root.Find("palette"), rows = root.Find("blocks");
            if (!size || size->list.size() != 3 || !palette || !rows)
                return {};
            for (auto& s : size->list)
                if (s.integer < 1 || s.integer > 64)
                    return {};
            auto point = [](const nbt::Value* v) {
                return Point{int(v->list[0].integer), int(v->list[1].integer), int(v->list[2].integer)};
            };
            Model model;
            model.size = point(size);
            std::vector<std::array<uint16_t, 4>> ids;
            for (const auto& block : palette->list) {
                auto& id = ids.emplace_back();
                for (int i = 0; i < 4; ++i)
                    id[i] = Material(block.String("Name"), block.Find("Properties"), i);
            }
            for (const auto& row : rows->list) {
                auto p = row.Find("pos");
                size_t k = row.Int("state", -1);
                if (!p || p->list.size() != 3 || k >= ids.size())
                    continue;
                auto loc = point(p);
                if (!model.Bounds({}, 0).Contains(loc))
                    continue;
                const auto& state = palette->list[k];
                auto name = state.String("Name");
                if (name == "minecraft:structure_void" || name == "minecraft:structure_block")
                    continue;
                auto id = ids[k];
                if (name == "minecraft:jigsaw") {
                    auto tag = row.Find("nbt"), props = state.Find("Properties");
                    if (!tag || !props)
                        continue;
                    auto orientation = props->String("orientation");
                    auto at = orientation.find('_');
                    if (at == std::string::npos)
                        continue;
                    int front = Direction(orientation.substr(0, at)),
                        top = Direction(orientation.substr(at + 1));
                    if (front >= 6 || top >= 6)
                        continue;
                    int pool =
                        int(std::find(std::begin(poolNames), std::end(poolNames), tag->String("pool")) -
                            std::begin(poolNames));
                    model.ports.push_back({loc, front, top, pool, int(tag->Int("selection_priority")),
                                           int(tag->Int("placement_priority")),
                                           tag->String("joint") == "aligned", tag->String("name"),
                                           tag->String("target")});
                    name = tag->String("final_state");
                    id.fill(Material(name, nullptr, 0));
                }
                if (id[0] || name == "minecraft:air")
                    model.cells.push_back({loc, id});
            }
            return model;
        }
        struct Piece {
            Choice choice;
            Point origin;
            int rotation;
            Box box;
        };
        struct Space {
            Box bounds;
            std::vector<Box> occupied;
        };
        struct Task {
            Piece piece;
            int depth;
            Space* space;
        };
        template <class T> void Shuffle(T& items, LegacyRandom& rng, int first = 0) {
            for (int n = int(items.size()) - first; n > 1; --n)
                std::swap(items[first + n - 1], items[first + rng.NextInt(n)]);
        }
        std::vector<int> Order(const Model& model, LegacyRandom& rng) {
            std::vector<int> result(model.ports.size());
            std::iota(result.begin(), result.end(), 0);
            Shuffle(result, rng);
            std::stable_sort(result.begin(), result.end(), [&](int a, int b) {
                return model.ports[a].priority > model.ports[b].priority;
            });
            return result;
        }
    }
    struct TrialChambers::Data {
        int64_t seed;
        std::string dir;
        std::array<std::once_flag, std::size(templateNames)> once;
        std::array<Model, std::size(templateNames)> models;
        ChunkCache<std::vector<Piece>> layouts{64};
        ChunkPos Candidate(int rx, int rz) const {
            LegacyRandom grid(WrapAdd(seed, 94251327LL + 341873128712LL * rx + 132897987541LL * rz));
            return {rx * 34 + grid.NextInt(22), rz * 34 + grid.NextInt(22)};
        }
        const Model& Get(int i) {
            std::call_once(once[i], [&] {
                models[i] = ReadModel(dir, i);
            });
            return models[i];
        }
        std::vector<Piece> Assemble(int x, int z, const std::function<int(int, int, int)>& biome) {
            LegacyRandom world(seed);
            const auto a = world.NextLong(), b = world.NextLong();
            LegacyRandom rng(WrapMul(x, a) ^ WrapMul(z, b) ^ seed);
            const int y = rng.NextInt(21) - 40;
            const int turn = rng.NextInt(4);
            const auto start = pools[startPool];
            const auto first = entries[start.start + rng.NextInt(start.count)];
            const auto& model = Get(first.model);
            if (!model.size.x)
                return {};
            Point origin{x * 16, y - 1, z * 16};
            Box box = model.Bounds(origin, turn);
            int mx = box.lo.x + (box.hi.x - box.lo.x + 1) / 2, mz = box.lo.z + (box.hi.z - box.lo.z + 1) / 2;
            if (biome(mx, y, mz) == 190)
                return {};
            LegacyRandom alias(BlockSeed(origin.x, y, origin.z) ^ a);
            int ranged = alias.NextInt(3);
            int variant[] = {ranged, ranged, alias.NextInt(3), alias.NextInt(4)};
            std::vector<Piece> pieces{{first, origin, turn, box}};
            std::deque<Space> spaces;
            spaces.push_back({{{mx - 116, -54, mz - 116}, {mx + 116, y + 116, mz + 116}}, {box}});
            std::multimap<int, Task, std::greater<int>> tasks;
            tasks.emplace(0, Task{pieces.front(), 0, &spaces.front()});
            while (!tasks.empty()) {
                auto task = tasks.begin()->second;
                tasks.erase(tasks.begin());
                const auto& parent = task.piece;
                const auto& source = Get(parent.choice.model);
                Space* inside = nullptr;
                for (int i : Order(source, rng)) {
                    const auto& port = source.ports[i];
                    int face = Turn(port.face, parent.rotation);
                    Point target = parent.origin + port.pos.Rotate(parent.rotation) + step[face];
                    Space* space = task.space;
                    if (parent.box.Contains(target)) {
                        if (!inside)
                            inside = &spaces.emplace_back(Space{parent.box, {}});
                        space = inside;
                    }
                    std::vector<Choice> options;
                    auto append = [&](int index) {
                        if (index >= int(std::size(pools)))
                            return;
                        const auto& p = pools[index];
                        int firstIndex = int(options.size());
                        options.insert(options.end(), entries + p.start, entries + p.start + p.count);
                        Shuffle(options, rng, firstIndex);
                    };
                    if (port.pool < int(std::size(pools))) {
                        if (task.depth < 20)
                            append(port.pool);
                        append(pools[port.pool].backup);
                    } else if (port.pool > int(std::size(pools)) && port.pool < int(std::size(poolNames)) &&
                               task.depth < 20) {
                        int slot = port.pool - int(std::size(pools)) - 1;
                        options.push_back({spawners[slot][variant[slot]], false});
                    }
                    auto connect = [&] {
                        for (auto option : options) {
                            if (option.model < 0)
                                return;
                            const auto& candidate = Get(option.model);
                            std::array<int, 4> turns{0, 1, 2, 3};
                            Shuffle(turns, rng);
                            for (int r : turns)
                                for (int j : Order(candidate, rng)) {
                                    const auto& port2 = candidate.ports[j];
                                    if (port2.name != port.target ||
                                        Turn(port2.face, r) != (face < 4 ? (face + 2) % 4 : face ^ 1))
                                        continue;
                                    if (port.aligned && Turn(port2.top, r) != Turn(port.top, parent.rotation))
                                        continue;
                                    auto anchor = target - port2.pos.Rotate(r);
                                    auto bounds = candidate.Bounds(anchor, r);
                                    if (!space->bounds.Contains(bounds.lo) ||
                                        !space->bounds.Contains(bounds.hi))
                                        continue;
                                    if (std::any_of(space->occupied.begin(), space->occupied.end(),
                                                    [&](Box used) {
                                                        return used.Touches(bounds);
                                                    }))
                                        continue;
                                    space->occupied.push_back(bounds);
                                    pieces.push_back({option, anchor, r, bounds});
                                    if (task.depth < 20)
                                        tasks.emplace(port.placement,
                                                      Task{pieces.back(), task.depth + 1, space});
                                    return;
                                }
                        }
                    };
                    connect();
                }
            }
            return pieces;
        }
    };
    TrialChambers::TrialChambers(int64_t seed, std::string dir) : data(std::make_shared<Data>()) {
        data->seed = seed;
        data->dir = std::move(dir);
    }
    bool TrialChambers::Locate(int x, int z, int radius, int& outX, int& outZ,
                               const std::function<int(int, int, int)>& biome) const {
        const auto region = [](int v) { return v / 34 - (v % 34 < 0); };
        std::vector<std::pair<int64_t, ChunkPos>> candidates;
        for (int rx = region((x >> 4) - radius); rx <= region((x >> 4) + radius); ++rx)
            for (int rz = region((z >> 4) - radius); rz <= region((z >> 4) + radius); ++rz) {
                const auto pos = data->Candidate(rx, rz);
                const int64_t dx = pos.x * 16LL - x, dz = pos.z * 16LL - z;
                const auto distance = dx * dx + dz * dz;
                if (distance <= 256LL * radius * radius)
                    candidates.emplace_back(distance, pos);
            }
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& entry : candidates) {
            const auto pos = entry.second;
            const auto plan = data->layouts.Get(pos.x, pos.z, [&] {
                return data->Assemble(pos.x, pos.z, biome);
            });
            if (plan->empty())
                continue;
            const auto& box = plan->front().box;
            outX = (box.lo.x + box.hi.x) / 2;
            outZ = (box.lo.z + box.hi.z) / 2;
            return true;
        }
        return false;
    }

    void TrialChambers::Place(ChunkPos pos, ChunkColumn& column,
                              const std::function<int(int, int, int)>& biome) const {
        auto region = [](int v) {
            return v / 34 - (v % 34 < 0);
        };
        const auto& blocks = Blocks::Get();
        const auto bulb = blocks.Id("waxed_copper_bulb");
        for (int rx = region(pos.x - 9); rx <= region(pos.x + 9); ++rx)
            for (int rz = region(pos.z - 9); rz <= region(pos.z + 9); ++rz) {
                const auto [x, z] = data->Candidate(rx, rz);
                if (std::abs(x - pos.x) > 9 || std::abs(z - pos.z) > 9)
                    continue;
                auto plan = data->layouts.Get(x, z, [&] {
                    return data->Assemble(x, z, biome);
                });
                for (const auto& piece : *plan) {
                    const auto& box = piece.box;
                    if ((box.lo.x >> 4) > pos.x || (box.hi.x >> 4) < pos.x || (box.lo.z >> 4) > pos.z ||
                        (box.hi.z >> 4) < pos.z)
                        continue;
                    for (const auto& cell : data->Get(piece.choice.model).cells) {
                        Point p = piece.origin + cell.pos.Rotate(piece.rotation);
                        if ((p.x >> 4) != pos.x || (p.z >> 4) != pos.z)
                            continue;
                        auto id = cell.ids[piece.rotation];
                        if (piece.choice.weather && id && blocks.SameKind(id, bulb)) {
                            LegacyRandom wear(WideBlockSeed(p.x, p.y, p.z));
                            const char* type = wear.NextFloat() < .1f       ? "waxed_oxidized_copper_bulb"
                                               : wear.NextFloat() < 1.f / 3 ? "waxed_weathered_copper_bulb"
                                               : wear.NextFloat() < .5f     ? "waxed_exposed_copper_bulb"
                                                                            : nullptr;
                            if (type)
                                id = blocks.IdWith(type, {{"lit", true}});
                        }
                        column.Set(p.x & 15, p.y, p.z & 15, id);
                    }
                }
            }
    }
}

#include "client/features/mods/ModActorsState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/features/mods/ModBlockShapes.hpp"
#include "client/systems/blocks/BlockCollision.hpp"
#include "client/systems/hand/HandRenderer.hpp"
#include "client/systems/hud/HudState.hpp"
#include "client/systems/renderer/LevelRenderer.hpp"
#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <shared_mutex>
#include <unordered_set>

namespace perlin {
    namespace {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;
        using FrameMesh = entity::EntityRenderer::FrameIn::ModMesh;

        constexpr size_t kMostGhosts = 65536, kMostNames = 256, kMostLists = 64;
        constexpr int kWidestSearch = 128;
        constexpr size_t kMostMarked = 4096;   // blocks shown for one highlight, the nearest ones
        constexpr size_t kMostInColumn = 8192; // blocks kept for one column of chunks
        constexpr int kColumnsPerFrame = 6;

        struct CellHash {
            size_t operator()(const glm::ivec3& cell) const {
                return static_cast<size_t>(cell.x) * 73856093u ^ static_cast<size_t>(cell.y) * 19349663u ^
                       static_cast<size_t>(cell.z) * 83492791u;
            }
        };

        // A mesh that stays on the graphics card until its blocks change.
        struct KeptMesh {
            uint32_t mesh = 0;
            glm::dvec3 origin{0.0};

            void Drop(RenderContext& renderer) {
                if (mesh)
                    renderer.UiDestroyMesh(mesh);
                mesh = 0;
            }
            void Upload(RenderContext& renderer, const std::vector<UiVertex>& vertices) {
                Drop(renderer);
                if (vertices.empty())
                    return;
                std::vector<uint32_t> indices(vertices.size());
                for (uint32_t i = 0; i < indices.size(); ++i)
                    indices[i] = i;
                mesh = renderer.UiCreateMesh(vertices.data(), static_cast<uint32_t>(vertices.size()),
                                             indices.data(), static_cast<uint32_t>(indices.size()));
            }
            void Show(std::vector<FrameMesh>& out, uint32_t texture, bool depthTest) const {
                if (!mesh)
                    return;
                FrameMesh shown;
                shown.mesh = mesh;
                shown.origin = origin;
                shown.texture = texture;
                shown.depthTest = depthTest;
                out.push_back(std::move(shown));
            }
        };

        bool FullCube(std::span<const attachable::Quad> quads) {
            uint32_t sides = 0;
            for (const auto& quad : quads)
                if (const int side = mods::FullSide(std::to_array(quad.p)); side >= 0)
                    sides |= 1u << side;
            return sides == 0x3F;
        }
    }

    // Belongs to the main thread.
    struct ModHost::ModActorsState::BlockPieces {
        struct Ghosts {
            ui::HudItem item;
            std::vector<abi::GhostBlock> cells;
            KeptMesh kept;
            const void* quads = nullptr;
            uint32_t texture = 0;
        };
        struct Column {
            uint64_t version = 0, incarnation = 0;
            std::vector<glm::ivec3> cells;
        };
        struct Marked {
            uint64_t seen = 0;
            std::vector<int8_t> matches; // by block id, -1 until its name was read
            std::map<std::pair<int, int>, Column> columns;
            glm::ivec3 centre{INT32_MIN};
            KeptMesh kept;
            bool stale = true;
            Highlight look;
        };
        RenderContext* renderer = nullptr;
        const Level* level = nullptr;
        uint64_t ghostSerial = 0;
        std::map<std::string, Ghosts> ghosts;
        std::unordered_set<glm::ivec3, CellHash> solid;
        std::map<std::pair<std::string, std::string>, Marked> marked;
        uint64_t round = 0;

        void Use(RenderContext& now, const Level* world) {
            if (renderer != &now) {
                // The meshes went away with the renderer that made them.
                for (auto& [name, group] : ghosts)
                    group.kept.mesh = 0, group.quads = nullptr;
                for (auto& [key, mark] : marked)
                    mark.kept.mesh = 0, mark.stale = true;
                renderer = &now;
            }
            if (level != world) {
                for (auto& [key, mark] : marked) {
                    mark.columns.clear();
                    mark.matches.clear();
                    mark.stale = true;
                }
                level = world;
            }
        }
        void Regroup(const mods::OwnedValues<std::string, GhostList>& lists) {
            for (auto& [name, group] : ghosts)
                group.kept.Drop(*renderer);
            ghosts.clear();
            solid.clear();
            lists.Each([&](const std::string&, const std::string&, const GhostList& list) {
                for (const auto& block : *list) {
                    auto& group = ghosts[block.name];
                    group.item.name = block.name;
                    group.item.count = 1;
                    group.cells.push_back(block);
                }
            });
        }
        void ShowGhosts(HandRenderer& hand, std::vector<FrameMesh>& out);
        void Scan(Marked& mark, const Level& world, glm::ivec3 centre, int& budget);
        void Build(Marked& mark, const Level& world, const BlockLibrary* blocks);
    };

    void ModHost::ModActorsState::BlockPieces::ShowGhosts(HandRenderer& hand, std::vector<FrameMesh>& out) {
        bool changed = false;
        for (auto& [name, group] : ghosts) {
            // The model arrives late while the blocks load, and again after a change of packs.
            const auto look = hand.WorldModel(group.item);
            changed |= group.quads != look.quads.data() || group.texture != look.texture;
        }
        if (changed) {
            solid.clear();
            for (auto& [name, group] : ghosts)
                if (FullCube(hand.WorldModel(group.item).quads))
                    for (const auto& block : group.cells)
                        solid.emplace(block.x, block.y, block.z);
        }
        for (auto& [name, group] : ghosts) {
            const auto look = hand.WorldModel(group.item);
            if (changed) {
                group.quads = look.quads.data();
                group.texture = look.texture;
                const glm::ivec3 first(group.cells.front().x, group.cells.front().y, group.cells.front().z);
                group.kept.origin = first;
                std::vector<UiVertex> vertices;
                for (const auto& block : group.cells) {
                    const glm::ivec3 cell(block.x, block.y, block.z);
                    const uint32_t colour = mods::RendererColour(block.color);
                    for (const auto& quad : look.quads) {
                        const int side = mods::FullSide(std::to_array(quad.p));
                        if (side >= 0) {
                            glm::ivec3 next = cell;
                            next[side / 2] += side % 2 ? 1 : -1;
                            if (solid.contains(next))
                                continue;
                        }
                        const float light =
                            0.7f + 0.3f * std::max(quad.n.y, 0.0f) - 0.15f * std::abs(quad.n.x);
                        const uint32_t lit = mods::ShadedColour(colour, light);
                        for (const size_t i : {0, 1, 2, 0, 2, 3}) {
                            // A little smaller, so that it does not fight with the blocks around it.
                            const glm::vec3 at = glm::vec3(cell - first) + 0.5f + (quad.p[i] - 0.5f) * 0.998f;
                            vertices.push_back({at.x, at.y, at.z, lit, quad.uv[i].x, quad.uv[i].y});
                        }
                    }
                }
                group.kept.Upload(*renderer, vertices);
            }
            group.kept.Show(out, group.texture, true);
        }
    }

    void ModHost::ModActorsState::BlockPieces::Scan(Marked& mark, const Level& world, glm::ivec3 centre,
                                                    int& budget) {
        const std::shared_lock lock(world.mutex, std::try_to_lock);
        if (!lock.owns_lock())
            return;
        const int radius = mark.look.radius;
        const glm::ivec2 low{(centre.x - radius) >> 4, (centre.z - radius) >> 4},
            high{(centre.x + radius) >> 4, (centre.z + radius) >> 4};
        if (std::erase_if(mark.columns, [&](const auto& entry) {
                const auto& [x, z] = entry.first;
                return x < low.x || x > high.x || z < low.y || z > high.y || !world.chunks.contains({x, z});
            }))
            mark.stale = true;
        const auto matches = [&](uint16_t id) {
            if (id >= mark.matches.size())
                mark.matches.resize(size_t{id} + 1, -1);
            int8_t& known = mark.matches[id];
            if (known < 0)
                known = std::ranges::contains(mark.look.names, BlockRegistry::Instance().Name(id));
            return known > 0;
        };
        for (int x = low.x; x <= high.x; ++x)
            for (int z = low.y; z <= high.y; ++z) {
                const auto found = world.chunks.find({x, z});
                if (found == world.chunks.end())
                    continue;
                const Chunk& chunk = found->second;
                const auto kept = mark.columns.find({x, z});
                if (kept != mark.columns.end() && kept->second.version == chunk.version &&
                    kept->second.incarnation == chunk.incarnation)
                    continue;
                if (budget-- <= 0)
                    return;
                Column column{chunk.version, chunk.incarnation, {}};
                const auto add = [&](int cx, int y, int cz) {
                    if (column.cells.size() < kMostInColumn)
                        column.cells.emplace_back(x * Chunk::SIZE + cx, y, z * Chunk::SIZE + cz);
                };
                for (int section = 0; section < Chunk::SECTION_COUNT; ++section) {
                    uint16_t same = 0;
                    const bool uniform = chunk.SectionUniform(section, same);
                    if (uniform && !matches(same))
                        continue;
                    std::array<uint16_t, Chunk::SIZE * Chunk::SIZE> layer;
                    for (int i = 0; i < Chunk::SIZE; ++i) {
                        const int y = Chunk::MIN_Y + section * Chunk::SIZE + i;
                        chunk.CopyRows(y, 0, Chunk::SIZE, 0, Chunk::SIZE, layer.data(), Chunk::SIZE);
                        for (int at = 0; at < Chunk::SIZE * Chunk::SIZE; ++at)
                            if (matches(layer[static_cast<size_t>(at)]))
                                add(at % Chunk::SIZE, y, at / Chunk::SIZE);
                    }
                }
                mark.stale |= !column.cells.empty() || kept != mark.columns.end();
                mark.columns[{x, z}] = std::move(column);
            }
    }

    void ModHost::ModActorsState::BlockPieces::Build(Marked& mark, const Level& world,
                                                     const BlockLibrary* blocks) {
        std::vector<glm::ivec3> cells;
        const auto away = [&](const glm::ivec3& cell) {
            const glm::i64vec3 way = glm::i64vec3(cell) - glm::i64vec3(mark.centre);
            return way.x * way.x + way.y * way.y + way.z * way.z;
        };
        const int64_t reach = int64_t{mark.look.radius} * mark.look.radius;
        for (const auto& [at, column] : mark.columns)
            std::ranges::copy_if(column.cells, std::back_inserter(cells), [&](const glm::ivec3& cell) {
                return away(cell) <= reach;
            });
        if (cells.size() > kMostMarked) {
            std::ranges::nth_element(cells, cells.begin() + kMostMarked, {}, away);
            cells.resize(kMostMarked);
        }
        mark.stale = false;
        mark.kept.origin = mark.centre;
        const LevelCollision shapes(world, blocks);
        const uint32_t colour = mods::RendererColour(mark.look.color);
        constexpr float kEdge = 0.03f, kOutside = 0.003f, kFill = 0.3f;
        std::vector<physics::Box> boxes;
        std::vector<UiVertex> vertices;
        for (const auto& cell : cells) {
            glm::vec3 lo(0.0f), hi(1.0f);
            boxes.clear();
            if (shapes.Selection(cell.x, cell.y, cell.z, boxes) && !boxes.empty()) {
                lo = glm::vec3(1.0f), hi = glm::vec3(0.0f);
                for (const auto& box : boxes) {
                    lo = glm::min(lo, glm::vec3(box.x0, box.y0, box.z0));
                    hi = glm::max(hi, glm::vec3(box.x1, box.y1, box.z1));
                }
            }
            lo += glm::vec3(cell - mark.centre) - kOutside;
            hi += glm::vec3(cell - mark.centre) + kOutside;
            if (mark.look.fill)
                mods::AddBoxSides(vertices, lo, hi, mods::FadedColour(colour, kFill));
            mods::AddBoxEdges(vertices, lo, hi, kEdge, colour);
        }
        mark.kept.Upload(*renderer, vertices);
    }

    void ModHost::ModActorsState::ShowBlocks(ModHost& host, entity::EntityRenderer::FrameIn& in) {
        auto& renderer = host.deps.renderer;
        if (!renderer || (!blockPieces && ghosts.Empty() && highlights.Empty()))
            return;
        if (!blockPieces)
            blockPieces = std::make_shared<BlockPieces>();
        auto& pieces = *blockPieces;
        pieces.Use(*renderer, host.modLevel);
        auto& out = host.modFrameMeshes;
        if (pieces.ghostSerial != ghosts.Serial()) {
            pieces.ghostSerial = ghosts.Serial();
            pieces.Regroup(ghosts);
        }
        if (host.modLevel)
            pieces.ShowGhosts(host.deps.handRenderer, out);

        ++pieces.round;
        const glm::ivec3 centre(glm::floor(in.camera));
        int budget = kColumnsPerFrame;
        highlights.Each([&](const std::string& plugin, const std::string& id, const Highlight& look) {
            auto& mark = pieces.marked[{plugin, id}];
            mark.seen = pieces.round;
            if (mark.look != look) {
                if (mark.look.names != look.names)
                    mark.matches.clear(), mark.columns.clear();
                mark.look = look;
                mark.stale = true;
            }
            if (!host.modLevel)
                return;
            pieces.Scan(mark, *host.modLevel, centre, budget);
            if (mark.centre != centre) {
                mark.centre = centre;
                mark.stale = true;
            }
            if (mark.stale)
                pieces.Build(mark, *host.modLevel,
                             host.deps.levelRenderer ? &host.deps.levelRenderer->Blocks() : nullptr);
            mark.kept.Show(out, 0, !look.throughWalls);
        });
        std::erase_if(pieces.marked, [&](auto& entry) {
            if (entry.second.seen == pieces.round)
                return false;
            entry.second.kept.Drop(*renderer);
            return true;
        });
        if (!out.empty())
            in.modMeshes = &out;
        if (ghosts.Empty() && highlights.Empty())
            blockPieces.reset();
    }

    void ModHost::ModActorsState::RegisterBlocks(ModHost& host) {
        auto& scope = host.scope;

        scope.Register(Op::GhostBlocksSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::GhostBlocksSetRequest>();
            if (!r.Ok() || r.Remaining() || in.id.empty() || in.id.size() > 64 ||
                in.blocks.size() > kMostGhosts)
                return Status::BadArguments;
            std::unordered_map<std::string, bool> names;
            for (auto& block : in.blocks) {
                if (block.name.empty() || block.name.size() > 256)
                    return Status::BadArguments;
                block.name = mods::FullName(block.name);
                names.emplace(block.name, false);
            }
            // A preview of blocks that do not exist would show nothing at all.
            const auto& registry = BlockRegistry::Instance();
            for (size_t id = 0; id < registry.Size(); ++id)
                if (const auto known = names.find(std::string(registry.Name(static_cast<uint16_t>(id))));
                    known != names.end())
                    known->second = true;
            if (std::ranges::any_of(names, [](const auto& entry) {
                    return !entry.second;
                }))
                return Status::NotFound;
            const std::lock_guard lock(mutex);
            if (in.blocks.empty()) {
                ghosts.Erase(ctx.plugin, in.id);
                return Status::Ok;
            }
            if (!ghosts.Has(ctx.plugin, in.id) && ghosts.Count(ctx.plugin) >= kMostLists)
                return Status::Failed;
            ghosts.Set(ctx.plugin, in.id,
                       std::make_shared<const std::vector<abi::GhostBlock>>(std::move(in.blocks)),
                       std::chrono::steady_clock::time_point::max());
            return Status::Ok;
        });

        scope.Register(Op::BlockHighlightSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::BlockHighlightSetRequest>();
            if (!r.Ok() || r.Remaining() || in.id.empty() || in.id.size() > 64 ||
                in.names.size() > kMostNames)
                return Status::BadArguments;
            const std::lock_guard lock(mutex);
            if (in.names.empty()) {
                highlights.Erase(ctx.plugin, in.id);
                return Status::Ok;
            }
            if (in.radius < 1 || in.radius > kWidestSearch)
                return Status::BadArguments;
            for (auto& name : in.names) {
                if (name.empty() || name.size() > 256)
                    return Status::BadArguments;
                name = mods::FullName(name);
            }
            if (!highlights.Has(ctx.plugin, in.id) && highlights.Count(ctx.plugin) >= kMostLists)
                return Status::Failed;
            highlights.Set(ctx.plugin, in.id,
                           Highlight{std::move(in.names), in.radius, in.color, in.fill, in.throughWalls},
                           std::chrono::steady_clock::time_point::max());
            return Status::Ok;
        });
    }
}

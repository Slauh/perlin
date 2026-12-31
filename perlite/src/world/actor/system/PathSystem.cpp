#include "world/actor/system/PathSystem.hpp"

#include "world/actor/ai/BedrockNavigation.hpp"
#include "world/level/block/Waterlog.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::server::actor {
    namespace {
        using navigation::Node;

        class Ground {
        public:
            Ground(const Level& level, const Body& body, navigation::Travel mode)
                : level(level), body(body), mode(mode) {}

            bool stands(Node n) const {
                const auto range = RangeOf(level.dimension);
                if (n.y < range.minY || n.y > range.MaxY()) {
                    return false;
                }
                const ChunkColumn* column = level.blocks().Column(n.x >> 4, n.z >> 4);
                if (!column) {
                    return false;
                }
                if (mode != navigation::Travel::Ground) {
                    const auto id = column->Get(n.x & 15, n.y, n.z & 15);
                    if (BlockHarmful(id) || level.collides(body, n.x + 0.5, n.y, n.z + 0.5))
                        return false;
                    if (mode == navigation::Travel::Air)
                        return !BlockLiquid(id);
                    return waterlog::IsWater(id) ||
                           waterlog::IsWater(column->GetLiquid(n.x & 15, n.y, n.z & 15));
                }
                if (n.y == range.minY)
                    return false;
                const uint16_t below = column->Get(n.x & 15, n.y - 1, n.z & 15);
                return !BlockHarmful(below) && !BlockHarmful(column->Get(n.x & 15, n.y, n.z & 15)) &&
                       BlockSolid(below) &&
                       !level.collides(body, n.x + 0.5, n.y, n.z + 0.5);
            }
            bool reaches(Node from, Node to) const {
                if (mode != navigation::Travel::Ground)
                    return true;
                if (to.y > from.y) {
                    return !level.collides(body, from.x + 0.5, to.y, from.z + 0.5);
                }
                // A valid landing alone does not guarantee an unobstructed descent.
                for (int y = from.y; y > to.y; --y)
                    if (level.collides(body, to.x + 0.5, y, to.z + 0.5) ||
                        BlockHarmful(level.block(to.x, y, to.z)))
                        return false;
                return true;
            }

        private:
            const Level& level;
            Body body;
            navigation::Travel mode;
        };

        Node nodeAt(double x, double y, double z) {
            const auto at = blockAt(x, y, z);
            return {at.x, at.y, at.z};
        }

        // Whether the way is free that a mob would walk straight ahead.
        bool blockedAhead(const Ground& ground, const Position& from, int height, double dx, double dz,
                          double length) {
            for (double way = 0.8; way < std::min(4.0, length + 0.1); way += 0.8) {
                const auto at = nodeAt(from.x + dx * way / length, height, from.z + dz * way / length);
                if (!ground.stands(at)) {
                    return true;
                }
            }
            return false;
        }

        // Skips the points that the mob has reached. False when there is nothing left to follow.
        bool advance(GroundPath& path, const Position& position, const Ground& ground) {
            for (; path.next < path.nodes.size(); ++path.next) {
                const Node node = path.nodes[path.next];
                if (std::abs(node.x + 0.5 - position.x) >= 0.38 ||
                    std::abs(node.z + 0.5 - position.z) >= 0.38 || std::abs(node.y - position.y) >= 0.75) {
                    return ground.stands(node);
                }
            }
            return false;
        }
    }

    void findPath(Self<ReadWrite<Goal>, Read<Position>, Read<Age>, Has<Creature>,
                       Maybe<Flies, Swims, InWater, OnGround, PathDelay, Decided, Target, MoveOrder>, Shape>
                      self,
                  Reach<GroundPath> paths, Change<GroundPath> path, Change<PathDelay> delays,
                  Change<Goal> goals, Shared<Level> level, SharedWrite<Budget> budget) {
        constexpr int kSearchEveryTicks = 20;
        const auto [goal, position, age] = *self;
        const bool beta = level->server.config.Beta();
        const bool flying = self.has<Flies>(), aquatic = self.has<Swims>();
        if ((beta && (flying || aquatic || self.has<InWater>())) ||
            (!flying && aquatic != self.has<InWater>()))
            return;
        const auto mode = flying    ? navigation::Travel::Air
                          : aquatic ? navigation::Travel::Water
                                    : navigation::Travel::Ground;
        const Ground ground(*level, bodyOf(self, self), mode);
        const Node start = nodeAt(position.x, position.y + 0.1, position.z);
        const Node end = nodeAt(goal.nextX, goal.nextY, goal.nextZ);
        if (auto* known = paths.find<GroundPath>(self);
            known && (navigation::Distance(known->goal, end) > 3 || !advance(*known, position, ground))) {
            const bool walked = known->next >= known->nodes.size();
            path.remove(self);
            // The way ends as close to the goal as a stroller can get.
            if (!beta && walked && !self.has<Decided>() && !self.has<Target>() && !self.has<MoveOrder>()) {
                goals.remove(self);
                return;
            }
        }
        const auto* delay = self.find<PathDelay>();
        if (!paths.find<GroundPath>(self) && (self.has<OnGround>() || flying || aquatic) &&
            (!delay || age.ticks >= delay->untilAge) && budget->pathSearches > 0) {
            const double dx = goal.nextX - position.x, dz = goal.nextZ - position.z,
                         length = std::hypot(dx, dz);
            bool blocked = false;
            if (flying || aquatic) {
                const double dy = goal.nextY - position.y;
                const double total = std::hypot(length, dy);
                for (double t = 0.6; t < std::min(total, 5.0); t += 0.6) {
                    if (!ground.stands(nodeAt(position.x + dx * t / total, position.y + dy * t / total,
                                              position.z + dz * t / total))) {
                        blocked = true;
                        break;
                    }
                }
            } else
                blocked = length > 1.0 && blockedAhead(ground, position, start.y, dx, dz, length);
            if (blocked) {
                --budget->pathSearches;
                auto stand = [&](Node at) {
                    return ground.stands(at);
                };
                auto move = [&](Node a, Node b) {
                    return ground.reaches(a, b);
                };
                auto nodes = beta ? navigation::Find(start, end, stand, move)
                                  : navigation::FindBedrock(start, end, mode, stand, move);
                if (!nodes.empty()) {
                    path.put(self, {std::move(nodes), 0, end});
                }
                delays.put(self, {age.ticks + kSearchEveryTicks});
            }
        }
        if (const auto* known = paths.find<GroundPath>(self)) {
            const Node node = known->nodes[known->next];
            goal.nextX = node.x + 0.5;
            goal.nextY = node.y;
            goal.nextZ = node.z + 0.5;
        }
    }
}

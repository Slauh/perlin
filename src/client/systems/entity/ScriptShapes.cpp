#include "client/systems/multiplayer/session/ScriptShapes.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

namespace perlin::entity {
    namespace {
        constexpr size_t kMostShapes = 8192;

        glm::dmat3 Rotation(const glm::dvec3& pitchYawRoll) {
            glm::dmat4 m(1.0);
            m = glm::rotate(m, pitchYawRoll.y, glm::dvec3(0, 1, 0));
            m = glm::rotate(m, pitchYawRoll.x, glm::dvec3(1, 0, 0));
            m = glm::rotate(m, pitchYawRoll.z, glm::dvec3(0, 0, 1));
            return glm::dmat3(m);
        }

        class Pen {
        public:
            Pen(ScriptShapes::Drawing& drawing, glm::dvec3 where, const ScriptShapes::Shape& shape)
                : out(drawing), origin(where), turn(Rotation(shape.rotation) * shape.scale), source(shape) {}

            void operator()(const ScriptShapes::Line&) {
                Straight();
            }

            void operator()(const ScriptShapes::Box& box) {
                const glm::dvec3 s = box.size;
                for (int axis = 0; axis < 3; ++axis) {
                    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
                    for (int corner = 0; corner < 4; ++corner) {
                        glm::dvec3 a(0.0);
                        a[u] = (corner & 1) ? s[u] : 0.0;
                        a[v] = (corner & 2) ? s[v] : 0.0;
                        glm::dvec3 b = a;
                        b[axis] = s[axis];
                        Local(a, b);
                    }
                }
            }

            void operator()(const ScriptShapes::Sphere& sphere) {
                Rings(glm::dvec3(1.0), sphere.segments);
            }

            void operator()(const ScriptShapes::Ellipsoid& ellipsoid) {
                Rings(ellipsoid.radii, ellipsoid.segments);
            }

            void operator()(const ScriptShapes::Circle& circle) {
                Ring({1, 0, 0}, {0, 0, 1}, glm::dvec3(0.0), circle.segments);
            }

            void operator()(const ScriptShapes::Prism& prism) {
                const double start = prism.square ? glm::quarter_pi<double>() : 0.0;
                const double reach = prism.square ? glm::root_two<double>() : 1.0;
                const auto point = [&](const glm::dvec2& radius, double y, int i) {
                    const double angle = start + glm::two_pi<double>() * i / prism.segments;
                    return glm::dvec3(std::cos(angle) * radius.x * reach, y,
                                      std::sin(angle) * radius.y * reach);
                };
                for (int i = 0; i < prism.segments; ++i) {
                    const glm::dvec3 low = point(prism.bottom, 0.0, i),
                                     high = point(prism.top, prism.height, i);
                    Local(low, point(prism.bottom, 0.0, i + 1));
                    Local(low, high);
                    if (prism.top != glm::dvec2(0.0))
                        Local(high, point(prism.top, prism.height, i + 1));
                }
            }

            void operator()(const ScriptShapes::Arrow& arrow) {
                Straight();
                if (!source.end)
                    return;
                const glm::dvec3 tip = *source.end, along = tip - origin;
                const double length = glm::length(along);
                if (length < 1e-6)
                    return;
                const glm::dvec3 forward = along / length;
                const glm::dvec3 side = glm::normalize(glm::cross(
                    forward, std::abs(forward.y) > 0.99 ? glm::dvec3(1, 0, 0) : glm::dvec3(0, 1, 0)));
                const glm::dvec3 up = glm::cross(side, forward);
                const glm::dvec3 base = tip - forward * (arrow.headLength * source.scale);
                const double radius = arrow.headRadius * source.scale;
                const auto rim = [&](int i) {
                    const double angle = glm::two_pi<double>() * i / arrow.segments;
                    return base + (side * std::cos(angle) + up * std::sin(angle)) * radius;
                };
                for (int i = 0; i < arrow.segments; ++i) {
                    World(rim(i), tip);
                    World(rim(i), rim(i + 1));
                }
            }

            void operator()(const ScriptShapes::Text& text) {
                if (text.text.empty())
                    return;
                ScriptShapes::Label label{.text = text.text,
                                          .at = origin,
                                          .scale = static_cast<float>(source.scale),
                                          .colour = source.colour,
                                          .background = text.background,
                                          .orientation = std::nullopt,
                                          .depthTest = text.depthTest,
                                          .backBackground = text.backBackground,
                                          .backText = text.backText};
                if (!text.facesCamera)
                    label.orientation = glm::mat3(Rotation(source.rotation));
                out.labels.push_back(std::move(label));
            }

        private:
            void World(const glm::dvec3& a, const glm::dvec3& b) {
                out.lines.push_back({a, b, source.colour});
            }
            void Local(const glm::dvec3& a, const glm::dvec3& b) {
                World(origin + turn * a, origin + turn * b);
            }
            void Straight() {
                if (source.end)
                    World(origin, *source.end);
            }
            void Ring(const glm::dvec3& u, const glm::dvec3& v, const glm::dvec3& centre, int segments) {
                const auto point = [&](int i) {
                    const double angle = glm::two_pi<double>() * i / segments;
                    return centre + u * std::cos(angle) + v * std::sin(angle);
                };
                for (int i = 0; i < segments; ++i)
                    Local(point(i), point(i + 1));
            }
            void Rings(const glm::dvec3& r, int segments) {
                Ring({r.x, 0, 0}, {0, 0, r.z}, glm::dvec3(0.0), segments);
                Ring({r.x, 0, 0}, {0, r.y, 0}, glm::dvec3(0.0), segments);
                Ring({0, r.y, 0}, {0, 0, r.z}, glm::dvec3(0.0), segments);
            }

            ScriptShapes::Drawing& out;
            glm::dvec3 origin;
            glm::dmat3 turn;
            const ScriptShapes::Shape& source;
        };
    }

    const ScriptShapes::Shape* ScriptShapes::Find(uint64_t id) const {
        const auto found = shapes.find(id);
        return found == shapes.end() ? nullptr : &found->second;
    }

    void ScriptShapes::Put(uint64_t id, Shape shape) {
        if (shapes.size() < kMostShapes || shapes.contains(id))
            shapes.insert_or_assign(id, std::move(shape));
    }

    void ScriptShapes::Draw(int dimension, const glm::dvec3& camera, const ActorPosition& actor,
                            Clock::time_point now, Drawing& out) {
        constexpr int kAnyDimension = 3;
        out.lines.clear();
        out.labels.clear();
        std::erase_if(shapes, [&](const auto& entry) {
            return entry.second.expires && now >= *entry.second.expires;
        });
        for (const auto& [id, stored] : shapes) {
            if (stored.dimension && *stored.dimension != kAnyDimension && *stored.dimension != dimension)
                continue;
            const Shape* shape = &stored;
            Shape moved;
            if (stored.entity) {
                const auto where = actor ? actor(*stored.entity) : std::nullopt;
                if (!where)
                    continue;
                moved = stored;
                moved.at += *where;
                if (moved.end)
                    *moved.end += *where;
                shape = &moved;
            }
            if (shape->maxDistance && glm::distance(camera, shape->at) > *shape->maxDistance)
                continue;
            std::visit(Pen(out, shape->at, *shape), shape->form);
        }
    }
}

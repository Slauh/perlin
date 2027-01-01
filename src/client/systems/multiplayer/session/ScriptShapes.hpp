#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace perlin::entity {
    // The lines and texts that a server's scripts draw in the world.
    class ScriptShapes {
    public:
        using Clock = std::chrono::steady_clock;

        struct Line {};
        struct Box {
            glm::dvec3 size{1.0};
        };
        struct Sphere {
            int segments = 20;
        };
        struct Circle {
            int segments = 20;
        };
        struct Arrow {
            double headLength = 1.0, headRadius = 0.5;
            int segments = 4;
        };
        struct Text {
            std::string text;
            std::optional<uint32_t> background;
            bool facesCamera = true;
            bool depthTest = true;
            bool backBackground = true, backText = true;
            std::optional<bool> shadow;
        };
        // A ring at the bottom and one at the top. A cone and a pyramid close to a point.
        struct Prism {
            glm::dvec2 bottom{1.0}, top{1.0};
            double height = 1.0;
            int segments = 20;
            bool square = false;
        };
        struct Ellipsoid {
            glm::dvec3 radii{1.0};
            int segments = 20;
        };
        using Form = std::variant<Line, Box, Sphere, Circle, Arrow, Text, Prism, Ellipsoid>;

        struct Shape {
            Form form;
            glm::dvec3 at{0.0};
            std::optional<glm::dvec3> end;
            glm::dvec3 rotation{0.0};
            double scale = 1.0;
            uint32_t colour = 0xFFFFFFFFu;
            std::optional<Clock::time_point> expires;
            std::optional<float> maxDistance;
            std::optional<int> dimension;
            std::optional<int64_t> entity;
        };

        struct Segment {
            glm::dvec3 a, b;
            uint32_t colour;
        };
        struct Label {
            std::string text;
            glm::dvec3 at;
            float scale = 1.0f;
            uint32_t colour = 0xFFFFFFFFu;
            std::optional<uint32_t> background;
            // Absent while the label turns to the camera.
            std::optional<glm::mat3> orientation;
            bool depthTest = true;
            bool backBackground = true, backText = true;
            std::optional<bool> shadow;
        };
        struct Drawing {
            std::vector<Segment> lines;
            std::vector<Label> labels;
            bool Empty() const {
                return lines.empty() && labels.empty();
            }
        };

        const Shape* Find(uint64_t id) const;
        void Put(uint64_t id, Shape shape);
        void Remove(uint64_t id) {
            shapes.erase(id);
        }
        void Clear() {
            shapes.clear();
        }
        bool Empty() const {
            return shapes.empty();
        }
        // Finds where an actor is drawn. An absent position leaves its shapes out.
        using ActorPosition = std::function<std::optional<glm::dvec3>(int64_t uniqueId)>;
        void Draw(int dimension, const glm::dvec3& camera, const ActorPosition& actor, Clock::time_point now,
                  Drawing& out);

    private:
        std::map<uint64_t, Shape> shapes;
    };
}

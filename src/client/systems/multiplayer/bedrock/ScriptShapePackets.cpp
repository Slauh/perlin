#include "client/systems/multiplayer/bedrock/ScriptShapePackets.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace perlin {
    using namespace proto;

    namespace {
        using Entry = ServerScriptDebugDrawerPacketShapesEntry;

        constexpr int kMostSegments = 64;
        constexpr double kFarthest = 3.0e7;

        enum Type : uint8_t {
            TypeLine,
            TypeBox,
            TypeSphere,
            TypeCircle,
            TypeText,
            TypeArrow,
            TypeCylinder,
            TypePyramid,
            TypeEllipsoid,
            TypeCone
        };

        double Finite(double value, double fallback = 0.0) {
            return std::isfinite(value) ? std::clamp(value, -kFarthest, kFarthest) : fallback;
        }

        glm::dvec3 Vector(const Vec3F& v) {
            return {Finite(v.x), Finite(v.y), Finite(v.z)};
        }

        // The packet has ARGB, vertices have ABGR.
        uint32_t VertexColour(int32_t argb) {
            const auto c = static_cast<uint32_t>(argb);
            return (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);
        }

        int Segments(int sent) {
            return std::clamp(sent, 3, kMostSegments);
        }

        // The payload is absent when the server keeps the settings of the last shape.
        entity::ScriptShapes::Form FormOf(uint8_t type, const Entry& e,
                                          const entity::ScriptShapes::Form* last) {
            using S = entity::ScriptShapes;
            const auto keep = [&]<class T>(T fallback) -> S::Form {
                const T* kept = last ? std::get_if<T>(last) : nullptr;
                return kept ? *kept : fallback;
            };
            switch (type) {
            case TypeBox:
                return e.boxData ? S::Form(S::Box{Vector(e.boxData->bound)}) : keep(S::Box{});
            case TypeSphere:
                return e.sphereData ? S::Form(S::Sphere{Segments(e.sphereData->segments)})
                                    : keep(S::Sphere{});
            case TypeCircle:
                return e.sphereData ? S::Form(S::Circle{Segments(e.sphereData->segments)})
                                    : keep(S::Circle{});
            case TypeText: {
                if (!e.textData)
                    return keep(S::Text{});
                S::Text text{.text = e.textData->text,
                             .facesCamera = !e.textData->useRotation,
                             .depthTest = e.textData->depthTest,
                             .backBackground = e.textData->showBackface,
                             .backText = e.textData->showTextBackface};
                if (e.textData->backgroundColor)
                    text.background = VertexColour(*e.textData->backgroundColor);
                return text;
            }
            case TypeArrow: {
                if (!e.arrowData)
                    return keep(S::Arrow{});
                return S::Arrow{Finite(e.arrowData->headLength.value_or(1.0f)),
                                Finite(e.arrowData->headRadius.value_or(0.5f)),
                                Segments(e.arrowData->segments.value_or(4))};
            }
            case TypeCylinder: {
                if (!e.cylinderData)
                    return keep(S::Prism{});
                const auto& c = *e.cylinderData;
                return S::Prism{.bottom = {Finite(c.radiusX.x), Finite(c.radiusZ.x)},
                                .top = {Finite(c.radiusX.z), Finite(c.radiusZ.z)},
                                .height = Finite(c.height),
                                .segments = Segments(c.segments)};
            }
            case TypePyramid: {
                S::Prism pyramid{.top = {0.0, 0.0}, .segments = 4, .square = true};
                if (!e.pyramidData)
                    return keep(pyramid);
                const auto& p = *e.pyramidData;
                pyramid.bottom = {Finite(p.width) * 0.5, Finite(p.depth.value_or(p.width)) * 0.5};
                pyramid.height = Finite(p.height);
                return pyramid;
            }
            case TypeEllipsoid:
                return e.ellipsoidData ? S::Form(S::Ellipsoid{Vector(e.ellipsoidData->radii),
                                                              Segments(e.ellipsoidData->segments)})
                                       : keep(S::Ellipsoid{});
            case TypeCone: {
                S::Prism cone{.top = {0.0, 0.0}};
                if (!e.coneData)
                    return keep(cone);
                const auto& c = *e.coneData;
                cone.bottom = {Finite(c.radii.x), Finite(c.radii.z)};
                cone.height = Finite(c.height);
                cone.segments = Segments(c.segments);
                return cone;
            }
            default:
                return S::Line{};
            }
        }
    }

    void bedrock::ApplyScriptShapes(entity::ScriptShapes& shapes, const ServerScriptDebugDrawerPacket& packet,
                                    entity::ScriptShapes::Clock::time_point now) {
        using Shapes = entity::ScriptShapes;
        for (const Entry& e : packet.shapes) {
            if (!e.shapeType) {
                shapes.Remove(e.networkId);
                continue;
            }
            const Shapes::Shape* known = shapes.Find(e.networkId);
            const auto type = static_cast<uint8_t>(*e.shapeType);
            Shapes::Form form = FormOf(type, e, known ? &known->form : nullptr);
            // A shape of the same kind keeps what the server leaves out.
            const bool update = known && known->form.index() == form.index();
            Shapes::Shape shape = update ? *known : Shapes::Shape{};
            shape.form = std::move(form);
            if (e.location)
                shape.at = Vector(*e.location);
            if (e.scale)
                shape.scale = Finite(*e.scale, 1.0);
            if (e.rotation)
                shape.rotation = Vector(*e.rotation);
            if (e.color)
                shape.colour = VertexColour(*e.color);
            if (e.maxRenderDistance)
                shape.maxDistance = *e.maxRenderDistance;
            if (e.dimension)
                shape.dimension = *e.dimension;
            if (e.attachedEntityId)
                shape.entity = *e.attachedEntityId;
            if (e.lineData)
                shape.end = Vector(e.lineData->end);
            else if (e.arrowData && e.arrowData->end)
                shape.end = Vector(*e.arrowData->end);
            if (e.timeLeft) {
                // Zero means that the shape stays.
                shape.expires.reset();
                if (*e.timeLeft > 0.0f && std::isfinite(*e.timeLeft))
                    shape.expires =
                        now + std::chrono::duration_cast<Shapes::Clock::duration>(
                                  std::chrono::duration<double>(std::min(double(*e.timeLeft), 1.0e6)));
            }
            shapes.Put(e.networkId, std::move(shape));
        }
    }
}

#include "client/systems/attachable/ModelArm.hpp"

#include "client/systems/attachable/Pose.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include <glm/glm.hpp>

namespace perlin::attachable {
    ModelArm ArmOfModel(const Geometry& model, bool right) {
        const std::string armName = right ? "rightarm" : "leftarm";
        const std::string sleeveName = right ? "rightsleeve" : "leftsleeve";
        const auto arm = std::ranges::find(model.bones, armName, &Bone::name);
        if (arm == model.bones.end())
            return {};
        // Parents come first.
        std::vector<std::string> parts;
        std::vector<bool> onArm(model.bones.size());
        for (size_t i = 0; i < model.bones.size(); ++i) {
            const Bone& bone = model.bones[i];
            onArm[i] = &bone == &*arm || (bone.parent >= 0 && onArm[static_cast<size_t>(bone.parent)]);
            if (onArm[i] && bone.name != sleeveName)
                parts.push_back(bone.name);
        }
        const glm::vec3 shoulder = arm->pivot;
        const auto build = [&](const std::vector<std::string>& bones) {
            BuiltMesh mesh;
            BuildMesh(
                model, {}, {}, mesh,
                [&bones](const std::string& bone) {
                    return std::ranges::contains(bones, bone);
                },
                nullptr, true, nullptr, BoxLayout::Bedrock);
            for (Quad& quad : mesh.body) {
                for (glm::vec3& p : quad.p)
                    p = {p.x - shoulder.x, shoulder.y - p.y, p.z - shoulder.z};
                quad.n.y = -quad.n.y;
                if (glm::dot(glm::cross(quad.p[1] - quad.p[0], quad.p[2] - quad.p[0]), quad.n) > 0.0f) {
                    std::swap(quad.p[1], quad.p[3]);
                    std::swap(quad.uv[1], quad.uv[3]);
                }
            }
            return std::move(mesh.body);
        };
        return {build(parts), build({sleeveName})};
    }
}

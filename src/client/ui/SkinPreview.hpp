#pragma once
#include <vector>
#include "client/systems/resources/TextureLoader.hpp"

namespace perlin::attachable {
    struct Geometry;
}

namespace perlin::ui {
    struct SkinView {
        // Replaces the usual player. The picture is then made as large as the model allows.
        const attachable::Geometry* model = nullptr;
        const std::vector<unsigned char>* skin = nullptr;
        int skinW = 0, skinH = 0;
        const std::vector<unsigned char>* cape = nullptr;
        int capeW = 0, capeH = 0;
        bool slim = false;
        float yaw = 0.0f, pitch = 0.0f;

        float headYaw = 0.0f, headPitch = 0.0f;
        bool showBody = true;
        bool jacket = true, leftSleeve = true, rightSleeve = true, leftPants = true, rightPants = true,
             hat = true;
        bool studioLighting = false;
    };
    Texture RenderSkin3D(const SkinView& view, int outW, int outH);
    bool GuessSlimSkin(const std::vector<unsigned char>& skin, int skinW, int skinH);
}

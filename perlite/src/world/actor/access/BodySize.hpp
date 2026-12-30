#pragma once
#include "world/actor/component/SizeClass.hpp"
#include "world/actor/mob/MobDef.hpp"

#include <algorithm>

namespace perlin::server::actor {
    // Metadata carries definition dimensions. Only physics uses the scaled dimensions.
    struct Body {
        float width = 0.6f, height = 1.8f, scale = 1.0f;
        float definitionWidth = width, definitionHeight = height;
    };

    constexpr Body measureBody(const MobDef& def, const SizeClass* size, bool baby) {
        if (size)
            return {size->width, size->height, 1.0f};
        const float adult = def.scale > 0 ? def.scale : 1.0f;
        const float scale = baby ? (def.babyScale > 0 ? def.babyScale : adult * 0.5f) : adult;
        const float width = baby && def.babyWidth > 0 ? def.babyWidth : def.width;
        const float height = baby && def.babyHeight > 0 ? def.babyHeight : def.height;
        return {std::max(0.005f, width * scale), std::max(0.005f, height * scale), scale, width, height};
    }
}

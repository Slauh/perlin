#pragma once
#include "client/systems/actor/Molang.hpp"

namespace perlin::entity {
    inline molang::Value ItemSlotToBoneName(const molang::Args& args) {
        if (args.empty() || !args.front().isString)
            return molang::Value::Str("");
        const auto& slot = args.front().s;
        if (slot == "main_hand" || slot == "slot.weapon.mainhand")
            return molang::Value::Str("rightitem");
        if (slot == "off_hand" || slot == "slot.weapon.offhand")
            return molang::Value::Str("leftitem");
        return molang::Value::Str(slot);
    }
}

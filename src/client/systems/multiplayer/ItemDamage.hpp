#pragma once

#include "protocol/Types.hpp"
#include "world/item/ArmorTrim.hpp"

namespace perlin {
    bool SetItemDamage(proto::ItemV4& item, int16_t damage);
    bool SetItemTrim(proto::ItemV4& item, const ArmorTrim& trim);
}

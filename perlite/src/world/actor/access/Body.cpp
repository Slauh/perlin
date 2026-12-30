#include "world/actor/access/Body.hpp"

#include "world/actor/component/SizeClass.hpp"
#include "world/actor/mob/MobDef.hpp"

namespace perlin::server::actor {
    Body bodyOf(const MobDef& def, const SizeClass* size, bool baby) {
        return measureBody(def, size, baby);
    }
}

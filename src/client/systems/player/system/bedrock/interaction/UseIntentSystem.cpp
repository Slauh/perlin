#include "client/systems/player/system/bedrock/interaction/UseIntentSystem.hpp"

namespace perlin::interaction {
    void requestUse(Query<Read<UseInput>, Read<UseTarget>, ReadWrite<UseClock>, Without<UsingItem>,
                          Maybe<PressAnswered, UseFinished, UseNeedsRelease, RepeatingUse>>
                        ready,
                    Change<PressAnswered> answered, Change<UseRequest> requests) {
        for (const auto [actor, input, target, clock] : ready.each()) {
            const bool aimsAtAir = target.use == blockuse::Use::Nothing;
            const bool due =
                input.held && (clock.beta ? clock.repeatDue() : target.buildDue.value_or(clock.repeatDue()));
            const bool throws = input.held && !clock.beta && aimsAtAir && ready.has<RepeatingUse>(actor) &&
                                clock.airUseReady();
            if (!input.pressed && !due && !throws) {
                continue;
            }
            clock.lastUseTick = clock.tick;
            clock.sinceUse = 0.0;
            if (ready.has<PressAnswered>(actor)) {
                continue;
            }
            const bool again = throws || (due && (clock.beta || ready.has<UseFinished>(actor)));
            const bool clicksAgain = target.use == blockuse::Use::Place ||
                                     target.use == blockuse::Use::Brush ||
                                     target.use == blockuse::Use::Spawn ||
                                     (target.use == blockuse::Use::Interact && target.buildDue);
            // A press uses the item in the air as well, right after the click on the block, unless the
            // block answered it. Servers hear the use of an item by that.
            const bool usesItem =
                input.pressed ? target.use != blockuse::Use::Interact && target.use != blockuse::Use::Brush
                              : again && aimsAtAir;
            requests.put(actor,
                         {.click = input.pressed || clicksAgain || (clock.beta && due),
                          .inAir = usesItem && clock.airUseReady() && !ready.has<UseNeedsRelease>(actor)});
        }
        answered.clear();
    }
}

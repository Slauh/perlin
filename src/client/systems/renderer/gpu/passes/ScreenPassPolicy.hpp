#pragma once

#include "client/systems/renderer/gpu/passes/Programs.hpp"
#include "util/Platform.hpp"
#include <conduit/types.hpp>

namespace perlin::gpu {
    constexpr bool AndroidScreenPasses(platform::Os os, conduit::api api, conduit::format screen,
                                       bool software, bool safeMode) {
        return os == platform::Os::Android && api == conduit::api::gles &&
               screen == conduit::format::rgba8_unorm && !software && !safeMode;
    }

    constexpr bool PostOutputView(View view) {
        return view == View::BlurOut || view == View::Up0 || view == View::Up1;
    }

    // The full-screen draw overwrites color but must leave the hand's clear depth untouched.
    template <class Stage> constexpr bool ScreenPostOutput(const Stage& stage) {
        return stage.kind == Stage::Kind::Pass && stage.toScreen && stage.overwrite && !stage.clearColor &&
               !stage.reuseDepth && stage.views.size() == 1 && PostOutputView(stage.views.front());
    }

    // A depth-tested overlay needs its own clear after a direct world draw. A depthless
    // overlay may skip that clear only if no later pass loads its result.
    constexpr bool CanShareGlesDepth(bool postOutput, bool overlayUsesDepth, bool discardOverlayDepth) {
        return postOutput || (!overlayUsesDepth && discardOverlayDepth);
    }
}

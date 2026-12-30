#pragma once
#include "network/java/JavaTextures.hpp"
#include "client/systems/actor/EntityTracker.hpp"
#include "client/systems/resources/TextureLoader.hpp"
#include <atomic>
#include <future>
#include <memory>
namespace perlin::java {
    // `incomplete` tells that something failed that may work later.
    std::shared_ptr<const entity::SkinData>
    DownloadTextures(const Textures& textures,
                     std::promise<std::shared_ptr<const entity::SkinData>> skinReady,
                     std::atomic<bool>& incomplete);
    // Brings the cape of a cape service into the 64x32 layout. Animated ones also give their frames.
    bool ReadProviderCape(const std::string& png, Texture& image,
                          std::shared_ptr<const std::vector<uint8_t>>& frames);
}

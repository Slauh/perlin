#pragma once
#include "client/systems/resources/SkinModel.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace perlin {

    struct SkinConfig {
        std::string skinPath;
        std::string capePath;
        bool slimArms = false;
        bool autoSlim = false;
    };

    struct LoadedSkin {
        int skinWidth = 0, skinHeight = 0;
        std::vector<uint8_t> skinRgba;
        int capeWidth = 0, capeHeight = 0;
        std::vector<uint8_t> capeRgba;
        bool slimArms = false;
        std::string skinId;
        std::string capeId;
        // The name of the skin tells other players that this one uses Perlin.
        bool perlinBadge = false;
        std::shared_ptr<const std::vector<uint8_t>> capeFrames;
        bool providerCape = false;
        // Only this player sees it. The game leaves the models of packs a player adds out of its packets.
        SkinModel model;
        bool hasSkin() const {
            return !skinRgba.empty();
        }
        bool hasCape() const {
            return !capeRgba.empty();
        }
        bool hasModel() const {
            return !model.json.empty();
        }
    };

    SkinConfig MakeSkinConfig(const std::string& skinPath, const std::string& capePath,
                              const std::map<std::string, bool>& slimByPath);

    bool DetectSlimSkin(const std::vector<uint8_t>& rgba, int width, int height);

    bool LoadSkinConfig(const SkinConfig& config, LoadedSkin& out, std::string& error);

    void ApplyDefaultSkin(LoadedSkin& skin, const std::string& vanillaRoot);

    std::vector<uint8_t> UpgradeLegacySkin(const std::vector<uint8_t>& rgba64x32);

    // Bedrock's alpha cleanup for a classic skin before drawing it (see persona::SkinValidator::validateAlpha)
    void ValidateSkinAlpha(std::vector<uint8_t>& rgba, int width, int height, bool customGeometry,
                           int modelTextureWidth = 64);

}

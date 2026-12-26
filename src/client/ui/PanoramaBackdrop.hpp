#pragma once
#include "client/systems/config/Options.hpp"
#include "client/systems/gfx/RenderContext.hpp"
#include "client/systems/resources/ServerPacks.hpp"
#include "client/systems/resources/TexturePack.hpp"
#include "client/systems/sprites/UiAssets.hpp"
#include "client/ui/TitlePanorama.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>

namespace perlin::ui {
    class PanoramaBackdrop {
    public:
        PanoramaBackdrop(const Options& options, std::unique_ptr<RenderContext>& renderer, UiAssets& assets,
                         TexturePack& texturePack, ServerPacks& serverPacks)
            : options(options), renderer(renderer), assets(assets), texturePack(texturePack),
              serverPacks(serverPacks) {}
        PanoramaBackdrop(const PanoramaBackdrop&) = delete;
        PanoramaBackdrop& operator=(const PanoramaBackdrop&) = delete;

        bool Draw(int fbW, int fbH, bool wantBlurred = false);
        bool Ready() const {
            return drawn;
        }

    private:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;
        using Images = std::array<PanoramaImage, 6>;
        using Textures = std::array<uint32_t, 6>;
        struct FaceSet {
            Textures active{}, staged{};
        };

        static Images DecodeFaces(const std::string& root);
        void ClearFaces(Textures& faces);
        bool StageFaces(FaceSet& set, const Images& images);
        RenderContext::UiTextureStatus FaceStatus(const Textures& faces);
        RenderContext::UiTextureStatus PublishFaces(FaceSet& set);
        void PollBlurred(int fbH, bool wait, TimePoint now);
        void PollFaces(TimePoint now);

        const Options& options;
        std::unique_ptr<RenderContext>& renderer;
        UiAssets& assets;
        TexturePack& texturePack;
        ServerPacks& serverPacks;
        FaceSet sharp, blurred;
        // Faces are decoded off the main thread; the previous faces stay on screen until the new
        // ones are uploaded, so a pack change never waits on PNG decoding.
        std::future<Images> faceJob, blurJob;
        uint64_t faceJobStamp = 0;
        bool facesStale = true;
        int blurKey = -1, blurJobKey = -1;
        uint64_t blurJobStamp = 0;
        TimePoint blurRetryAt;
        bool drawn = false;
        uint64_t packStamp = 0;
        uint64_t assetRevision = 0;
        std::string assetRoot;
        TimePoint clock, retryAt;
    };
}

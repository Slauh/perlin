#pragma once

#include <array>
#include <cstdint>

namespace perlin::gpu {
    // Opaque stock terrain only. The color and depth images are a pair and
    // remain unusable until the frame containing both writes is submitted.
    class TerrainReplay {
    public:
        enum class Action { Draw, Capture, Replay };

        // Large Metal views already have a separate visibility probe and
        // lighting cache. Smaller views must earn the extra resolve by timing it.
        static constexpr uint32_t metalProbeChunks = 512;
        static constexpr bool CanTimeMetal(uint64_t chunks, uint64_t pixels, bool timer) {
            return timer && chunks >= 128 && chunks < metalProbeChunks && pixels <= chunks * 16384;
        }
        struct Scene {
            std::array<float, 16> projection{};
            std::array<float, 3> camera{};
            std::array<float, 24> planes{};
            uint64_t mesh = 0, cave = 0;
            int radius = 0;
            bool cavesEnabled = false;
            bool operator==(const Scene&) const = default;
        };
        struct Lighting {
            uint64_t atlas = 0, lightmap = 0;
            std::array<float, 8> fog{};
            bool operator==(const Lighting&) const = default;
        };

        Action Select(const Scene& scene, const Lighting& lighting) {
            // Wait out motion and loading. A texture animation or a light
            // tick invalidates the pixels, not the camera's warmup.
            if (scene != scene_) {
                scene_ = scene;
                Invalidate();
            }
            if (lighting != lighting_) {
                lighting_ = lighting;
                // Remember the measured interval between animation ticks.
                // Capture the new tick immediately when previous ticks lasted
                // long enough. Never capture every third frame at 60 Hz
                // just before a 20 Hz texture change invalidates it again.
                periodic_ = unchanged_ == minInterval;
                unchanged_ = 0;
                ready_ = pending_ = false;
            }
            if (unchanged_ < minInterval)
                ++unchanged_;
            if (stable_ < warmup) {
                ++stable_;
                return Action::Draw;
            }
            if (ready_)
                return Action::Replay;
            return CanCapture() ? Action::Capture : Action::Draw;
        }

        void Invalidate() {
            stable_ = unchanged_ = 0;
            ready_ = pending_ = periodic_ = false;
        }
        bool CanCapture() const {
            return Stable() && !ready_ && !pending_;
        }
        bool Stable() const {
            return stable_ == warmup && (periodic_ || unchanged_ == minInterval);
        }
        void Captured() {
            pending_ = true;
        }
        void EndFrame(bool submitted) {
            if (!submitted)
                Invalidate();
            else if (pending_)
                ready_ = true;
            pending_ = false;
        }

    private:
        static constexpr unsigned warmup = 12;
        static constexpr unsigned minInterval = 4;
        Scene scene_{};
        Lighting lighting_{};
        unsigned stable_ = 0, unchanged_ = 0;
        bool ready_ = false, pending_ = false, periodic_ = false;
    };
}

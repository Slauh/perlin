#pragma once

#include <array>
#include <bit>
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
            bool SameView(const Scene& other) const {
                return camera == other.camera && projection == other.projection && planes == other.planes &&
                       radius == other.radius && cavesEnabled == other.cavesEnabled;
            }
        };
        struct Lighting {
            uint64_t atlas = 0, lightmap = 0;
            std::array<float, 8> fog{};
            bool operator==(const Lighting&) const = default;
        };

        const char* Change(const Scene& scene, const Lighting& lighting) const {
            if (!scene.SameView(scene_))
                return "view";
            if (scene.mesh != scene_.mesh || scene.cave != scene_.cave)
                return "geometry";
            if (lighting.atlas != lighting_.atlas)
                return "atlas";
            if (lighting.lightmap != lighting_.lightmap)
                return "lightmap";
            return lighting.fog != lighting_.fog ? "fog" : "none";
        }

        Action Select(const Scene& scene, const Lighting& lighting) {
            // Only a changed view needs a fresh camera warmup. Treat mesh
            // and visibility updates like lighting ticks: discard the pixels
            // immediately but keep the view history while standing still.
            const bool geometry = scene.mesh != scene_.mesh || scene.cave != scene_.cave;
            if (!scene.SameView(scene_)) {
                scene_ = scene;
                Invalidate();
            }
            if (geometry || lighting != lighting_) {
                scene_.mesh = scene.mesh;
                scene_.cave = scene.cave;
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
            slowSubmits_ = 0;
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
        bool CapturePending() const {
            return pending_;
        }
        // An infrequent indirect submission can block on the driver even
        // when replay is cheap. Require three stalls in the last 64 captures
        // before switching selection for this view. A camera move resets it.
        void ObserveGpuSubmit(double ms) {
            if (pending_)
                slowSubmits_ = (slowSubmits_ << 1) | static_cast<uint64_t>(ms >= 6.0);
        }
        bool PreferCpuCapture() const {
            return CanCapture() && std::popcount(slowSubmits_) >= 3;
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
        uint64_t slowSubmits_ = 0;
        unsigned stable_ = 0, unchanged_ = 0;
        bool ready_ = false, pending_ = false, periodic_ = false;
    };
}

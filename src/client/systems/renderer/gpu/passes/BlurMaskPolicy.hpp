#pragma once

#include <cstdint>

namespace perlin::gpu {
    // Feedback chooses the amount of work only. No depth data from an older
    // frame is used to accept or discard samples in the current frame.
    struct BlurMaskPolicy {
        bool enabled = true;
        bool pending = false;
        uint64_t issued = 0;
        uint64_t nextProbe = 0;

        bool Probe(uint64_t frame) const {
            return !pending && frame >= nextProbe;
        }

        bool UseMask(uint64_t frame) const {
            return enabled || Probe(frame);
        }

        void Issued(uint64_t frame) {
            issued = frame;
            pending = true;
            nextProbe = frame + 24;
        }

        bool Ready(uint64_t frame, uint32_t framesInFlight) const {
            return pending && frame > issued && frame - issued >= framesInFlight;
        }

        void Observe(const uint8_t* rgba, uint32_t pitch, uint32_t width, uint32_t height) {
            pending = false;
            if (!rgba || !width || !height)
                return;
            // Count a regular grid of at most 32 x 18 tiles. Skip row padding.
            const uint32_t dx = (width + 31) / 32;
            const uint32_t dy = (height + 17) / 18;
            unsigned safe = 0;
            unsigned count = 0;
            for (uint32_t y = dy / 2; y < height; y += dy) {
                const auto* row = rgba + uint64_t(y) * pitch;
                for (uint32_t x = dx / 2; x < width; x += dx) {
                    safe += row[4 * x] > 127;
                    ++count;
                }
            }
            // Require more evidence to re-enable the two passes than to
            // retain them. This keeps borderline scenes from oscillating.
            enabled = 100 * safe >= (enabled ? 20u : 30u) * count;
        }
    };
}

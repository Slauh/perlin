#pragma once
#include <chrono>
#include <cstdint>

namespace perlin::platform {
    struct GameSignals {
        enum Phase : uint32_t { Menu, Loading, Local, Online, Replay };
        Phase phase = Loading;
        uint32_t androidSdk = 0, mode = 0;
        bool reported = false, saver = false;
        int thermal = -1;
        static constexpr Phase Classify(bool loading, bool playing, bool local, bool replay) {
            if (loading)
                return Loading;
            if (!playing)
                return Menu;
            if (replay)
                return Replay;
            return local ? Local : Online;
        }
        bool Battery() const {
            return mode == 3;
        }
        int Limit(int fps) const {
            return Battery() && (fps <= 0 || fps > 60) ? 60 : fps;
        }
#ifdef __ANDROID__
        std::chrono::steady_clock::time_point nextPoll{};
        void Update(Phase next);
#else
        void Update(Phase next) {
            phase = next;
        }
#endif
    };
}

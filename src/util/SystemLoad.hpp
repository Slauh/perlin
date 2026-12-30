#pragma once
#include <chrono>
#include <cstdint>

namespace perlin::sysinfo {
    uint64_t UsedMemory();    // of the whole system, 0 when unknown
    uint64_t UptimeSeconds(); // of the system, 0 when unknown
    int UtcOffsetMinutes();

    struct GpuLoadState {
        uint64_t memory = 0; // 0 when unknown
        float load = -1.0f;  // 0 to 1
    };
    // What the driver tells about the only graphics card. With several there is no telling which one draws.
    GpuLoadState GpuState();

    // How busy the processors were since the last question but one.
    class CpuMeter {
    public:
        struct Load {
            float system = -1.0f, process = -1.0f; // 0 to 1, negative when unknown
        };
        CpuMeter();
        Load Read();

    private:
        struct Sample {
            std::chrono::steady_clock::time_point at;
            double busy = -1, total = -1, process = -1; // seconds, the first two over all processors
        };
        static Sample Take();
        Sample last;
        Load load;
    };
}

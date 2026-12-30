#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace perlin::platform {
    struct PadReport {
        int index = 0;
        std::string name;
        uint32_t buttons = 0;        // bit n is SDL gamepad button n
        std::array<float, 6> axes{}; // in the order of SDL
        bool gyro = false, accelerometer = false;
        int battery = -1; // percent
    };
    struct MotionReport {
        bool available = false;
        std::array<float, 3> gyro{}, accel{};
    };
    struct FingerReport {
        uint64_t id = 0;
        float x = 0, y = 0, pressure = 0;
    };
    struct TextReport {
        bool supported = false, visible = false;
        std::string composing;
    };
    struct TextArea {
        float x = 0, y = 0, width = 0, height = 0;
        bool operator==(const TextArea&) const = default;
    };
    struct PowerReport {
        int percent = -1; // unknown or no battery
        bool charging = false;
    };
    enum class DeviceResult { Done, NoSuchDevice, Unsupported };

    // Devices as plugins see them. Any thread may ask; the thread that owns the window does the work.
    class DeviceAccess {
    public:
        virtual ~DeviceAccess() = default;
        virtual std::vector<PadReport> Pads() = 0;
        // Zero strength stops it.
        virtual DeviceResult Rumble(int pad, float low, float high, uint32_t milliseconds) = 0;
        virtual DeviceResult Light(int pad, uint32_t rgb) = 0;
        virtual MotionReport Motion() = 0;
        virtual std::vector<FingerReport> Fingers() = 0;
        virtual TextReport Text() = 0;
        // Where the text goes that the player types, in framebuffer pixels.
        virtual void SetTextArea(std::optional<TextArea> area) = 0;
        // An empty shape gives the pointer back to the game.
        virtual DeviceResult SetPointer(const std::string& shape, bool visible) = 0;
        virtual void MovePointer(float x, float y) = 0;
        virtual PowerReport Power() = 0;
    };
}

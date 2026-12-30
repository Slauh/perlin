#pragma once
#include "client/platform/DeviceAccess.hpp"
#include "client/platform/sdl/DisplayMetrics.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>

namespace perlin {
    class Input;
}

namespace perlin::platform {
    // Nothing is polled until a plugin asks, and polling ends a while after the last question.
    class SdlDevices final : public DeviceAccess {
    public:
        ~SdlDevices() override;

        // The calls of plugins.
        std::vector<PadReport> Pads() override;
        DeviceResult Rumble(int pad, float low, float high, uint32_t milliseconds) override;
        DeviceResult Light(int pad, uint32_t rgb) override;
        MotionReport Motion() override;
        std::vector<FingerReport> Fingers() override;
        TextReport Text() override;
        void SetTextArea(std::optional<TextArea> area) override;
        DeviceResult SetPointer(const std::string& shape, bool visible) override;
        void MovePointer(float x, float y) override;
        PowerReport Power() override;

        // The rest belongs to the thread of the window. `main` is the gamepad that plays.
        void Pump(SDL_Window* window, SDL_Gamepad* main, Input* input, const display::Metrics& metrics);
        void PadAdded() {
            padsChanged = true;
        }
        void PadRemoved(SDL_JoystickID id);
        void NoteFinger(const FingerReport& finger, bool down);
        void ForgetFingers();
        void NoteComposing(const char* text);
        bool WantsText() const {
            return textWanted.load(std::memory_order_acquire);
        }
        int PadIndex(SDL_JoystickID id) const;
        // Releases everything while SDL still runs.
        void Close();

    private:
        using Clock = std::chrono::steady_clock;
        struct Slot {
            SDL_JoystickID id = 0; // 0 is a free place
            SDL_Gamepad* pad = nullptr;
            bool sensors = false;
            std::array<float, 6> sent{};
        };
        struct Asked {
            std::atomic<Clock::rep> until{0};
            void Now();
            bool Lately() const;
        };

        void Post(std::function<void()> work);
        void AwaitFresh(Asked& asked);
        void OpenPads(SDL_Gamepad* main);
        void ReportPads();
        void ReportMotion(SDL_Gamepad* main);
        void CloseMotion();
        void SendAxes(Input& input, SDL_Gamepad* main);
        Slot* Find(int index);

        std::mutex mutex;
        std::condition_variable fresh;
        uint64_t round = 0; // of the reports below
        bool pumping = false;
        std::vector<std::function<void()>> work;
        std::vector<PadReport> pads;
        std::vector<char> canRumble, canLight;
        MotionReport motion;
        std::vector<FingerReport> fingers;
        TextReport text;
        bool pointerSupported = false;
        PowerReport power;
        Clock::time_point nextPower{};

        Asked padsAsked, motionAsked, textAsked;
        std::atomic<bool> textWanted{false}, hasWork{false};

        std::vector<Slot> slots;
        std::atomic<bool> padsChanged{true};
        bool padsOpen = false, motionOpen = false;
        SDL_Sensor* gyro = nullptr;
        SDL_Sensor* accel = nullptr;
        Clock::time_point nextAxes{};
        SDL_Cursor* cursor = nullptr;
        bool cursorHidden = false;
        SDL_Window* target = nullptr;
        float windowPerPixelX = 1.0f, windowPerPixelY = 1.0f;
    };
}

#include "client/platform/sdl/SdlDevices.hpp"
#include "client/systems/input/Input.hpp"
#include "util/Platform.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::platform {
    namespace {
        constexpr auto kKeepAsking = std::chrono::seconds(2);
        constexpr auto kAxisPause = std::chrono::milliseconds(8);
        constexpr auto kPatience = std::chrono::milliseconds(20);

        float Axis(SDL_Gamepad* pad, int axis) {
            return std::clamp(
                static_cast<float>(SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(axis))) /
                    static_cast<float>(SDL_JOYSTICK_AXIS_MAX),
                -1.0f, 1.0f);
        }

        std::optional<SDL_SystemCursor> CursorShape(const std::string& shape) {
            constexpr std::pair<const char*, SDL_SystemCursor> kShapes[] = {
                {"arrow", SDL_SYSTEM_CURSOR_DEFAULT},      {"text", SDL_SYSTEM_CURSOR_TEXT},
                {"hand", SDL_SYSTEM_CURSOR_POINTER},       {"move", SDL_SYSTEM_CURSOR_MOVE},
                {"resize_h", SDL_SYSTEM_CURSOR_EW_RESIZE}, {"resize_v", SDL_SYSTEM_CURSOR_NS_RESIZE},
                {"wait", SDL_SYSTEM_CURSOR_WAIT}};
            for (const auto& [name, cursor] : kShapes)
                if (shape == name)
                    return cursor;
            return std::nullopt;
        }

        bool Can(SDL_Gamepad* pad, const char* property) {
            return SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), property, false);
        }
    }

    void SdlDevices::Asked::Now() {
        until.store((Clock::now() + kKeepAsking).time_since_epoch().count(), std::memory_order_relaxed);
    }

    bool SdlDevices::Asked::Lately() const {
        const auto end = until.load(std::memory_order_relaxed);
        return end && Clock::now().time_since_epoch().count() < end;
    }

    SdlDevices::~SdlDevices() = default;

    void SdlDevices::Post(std::function<void()> task) {
        std::lock_guard lock(mutex);
        work.push_back(std::move(task));
        hasWork.store(true, std::memory_order_release);
    }

    void SdlDevices::AwaitFresh(Asked& asked) {
        const bool before = asked.Lately();
        asked.Now();
        std::unique_lock lock(mutex);
        // Only the first question has to wait for an answer.
        if (before || !pumping)
            return;
        const uint64_t now = round;
        fresh.wait_for(lock, kPatience, [&] {
            return round >= now + 2;
        });
    }

    std::vector<PadReport> SdlDevices::Pads() {
        AwaitFresh(padsAsked);
        std::lock_guard lock(mutex);
        return pads;
    }

    DeviceResult SdlDevices::Rumble(int pad, float low, float high, uint32_t milliseconds) {
        AwaitFresh(padsAsked);
        {
            std::lock_guard lock(mutex);
            const auto known = std::ranges::find(pads, pad, &PadReport::index);
            if (known == pads.end())
                return DeviceResult::NoSuchDevice;
            if (!canRumble[static_cast<size_t>(known - pads.begin())])
                return DeviceResult::Unsupported;
        }
        const auto strength = [](float value) {
            return static_cast<Uint16>(std::lround(std::clamp(value, 0.0f, 1.0f) * 65535.0f));
        };
        Post([this, pad, low = strength(low), high = strength(high), milliseconds] {
            if (const Slot* slot = Find(pad))
                SDL_RumbleGamepad(slot->pad, low, high, milliseconds);
        });
        return DeviceResult::Done;
    }

    DeviceResult SdlDevices::Light(int pad, uint32_t rgb) {
        AwaitFresh(padsAsked);
        {
            std::lock_guard lock(mutex);
            const auto known = std::ranges::find(pads, pad, &PadReport::index);
            if (known == pads.end())
                return DeviceResult::NoSuchDevice;
            if (!canLight[static_cast<size_t>(known - pads.begin())])
                return DeviceResult::Unsupported;
        }
        Post([this, pad, color = rgb] {
            if (const Slot* slot = Find(pad))
                SDL_SetGamepadLED(slot->pad, static_cast<Uint8>(color >> 16), static_cast<Uint8>(color >> 8),
                                  static_cast<Uint8>(color));
        });
        return DeviceResult::Done;
    }

    MotionReport SdlDevices::Motion() {
        padsAsked.Now();
        AwaitFresh(motionAsked);
        std::lock_guard lock(mutex);
        return motion;
    }

    std::vector<FingerReport> SdlDevices::Fingers() {
        std::lock_guard lock(mutex);
        return fingers;
    }

    TextReport SdlDevices::Text() {
        AwaitFresh(textAsked);
        std::lock_guard lock(mutex);
        return text;
    }

    void SdlDevices::SetTextArea(std::optional<TextArea> area) {
        textWanted.store(area.has_value(), std::memory_order_release);
        Post([this, area] {
            if (!target)
                return;
            if (!area) {
                SDL_SetTextInputArea(target, nullptr, 0);
                return;
            }
            const SDL_Rect rect{static_cast<int>(area->x * windowPerPixelX),
                                static_cast<int>(area->y * windowPerPixelY),
                                std::max(1, static_cast<int>(area->width * windowPerPixelX)),
                                std::max(1, static_cast<int>(area->height * windowPerPixelY))};
            SDL_SetTextInputArea(target, &rect, 0);
        });
    }

    DeviceResult SdlDevices::SetPointer(const std::string& shape, bool visible) {
        const auto wanted = CursorShape(shape);
        if (!shape.empty() && !wanted)
            return DeviceResult::NoSuchDevice;
        // Phones have none, and on the Xbox the game shows and hides it by itself.
        if (!kDesktop)
            return DeviceResult::Unsupported;
        {
            std::lock_guard lock(mutex);
            if (!pointerSupported)
                return DeviceResult::Unsupported;
        }
        Post([this, wanted, visible] {
            SDL_Cursor* old = cursor;
            cursor = wanted ? SDL_CreateSystemCursor(*wanted) : nullptr;
            SDL_SetCursor(cursor ? cursor : SDL_GetDefaultCursor());
            if (old)
                SDL_DestroyCursor(old);
            const bool hide = wanted && !visible;
            if (hide)
                SDL_HideCursor();
            else if (cursorHidden)
                SDL_ShowCursor();
            cursorHidden = hide;
        });
        return DeviceResult::Done;
    }

    void SdlDevices::MovePointer(float x, float y) {
        if (!kDesktop)
            return;
        Post([this, x, y] {
            if (target && !SDL_GetWindowRelativeMouseMode(target))
                SDL_WarpMouseInWindow(target, x * windowPerPixelX, y * windowPerPixelY);
        });
    }

    PowerReport SdlDevices::Power() {
        constexpr auto kPowerPause = std::chrono::seconds(10);
        std::lock_guard lock(mutex);
        const auto now = Clock::now();
        if (now >= nextPower) {
            nextPower = now + kPowerPause;
            power = {};
            const auto state = SDL_GetPowerInfo(nullptr, &power.percent);
            power.charging = state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;
        }
        return power;
    }

    SdlDevices::Slot* SdlDevices::Find(int index) {
        if (index < 0 || static_cast<size_t>(index) >= slots.size() || !slots[index].pad)
            return nullptr;
        return &slots[index];
    }

    int SdlDevices::PadIndex(SDL_JoystickID id) const {
        const auto it = std::ranges::find(slots, id, &Slot::id);
        return it == slots.end() ? -1 : static_cast<int>(it - slots.begin());
    }

    void SdlDevices::PadRemoved(SDL_JoystickID id) {
        padsChanged = true;
        for (Slot& slot : slots)
            if (slot.id == id && id) {
                SDL_CloseGamepad(slot.pad);
                slot = {};
            }
    }

    void SdlDevices::NoteFinger(const FingerReport& finger, bool down) {
        std::lock_guard lock(mutex);
        const auto known = std::ranges::find(fingers, finger.id, &FingerReport::id);
        if (!down) {
            if (known != fingers.end())
                fingers.erase(known);
        } else if (known == fingers.end()) {
            fingers.push_back(finger);
        } else {
            *known = finger;
        }
    }

    void SdlDevices::ForgetFingers() {
        std::lock_guard lock(mutex);
        fingers.clear();
    }

    void SdlDevices::NoteComposing(const char* written) {
        std::lock_guard lock(mutex);
        text.composing = written ? written : "";
    }

    void SdlDevices::OpenPads(SDL_Gamepad* main) {
        if (!padsChanged.exchange(false) && padsOpen)
            return;
        padsOpen = true;
        const auto open = [&](SDL_JoystickID id) {
            if (!id || PadIndex(id) >= 0)
                return;
            SDL_Gamepad* pad = SDL_OpenGamepad(id);
            if (!pad)
                return;
            const auto place = std::ranges::find(slots, SDL_JoystickID{0}, &Slot::id);
            Slot& slot = place == slots.end() ? slots.emplace_back() : *place;
            slot = {id, pad, false, {}};
        };
        if (main)
            open(SDL_GetGamepadID(main));
        int count = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
            for (int i = 0; i < count; ++i)
                open(ids[i]);
            SDL_free(ids);
        }
    }

    void SdlDevices::ReportPads() {
        std::vector<PadReport> found;
        std::vector<char> rumble, light;
        for (size_t i = 0; i < slots.size(); ++i) {
            SDL_Gamepad* pad = slots[i].pad;
            if (!pad || !SDL_GamepadConnected(pad))
                continue;
            PadReport report;
            report.index = static_cast<int>(i);
            if (const char* name = SDL_GetGamepadName(pad))
                report.name = name;
            for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT && button < 32; ++button)
                if (SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(button)))
                    report.buttons |= 1u << button;
            for (int axis = 0; axis < static_cast<int>(report.axes.size()); ++axis)
                report.axes[static_cast<size_t>(axis)] = Axis(pad, axis);
            report.gyro = SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO);
            report.accelerometer = SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL);
            int percent = -1;
            SDL_GetGamepadPowerInfo(pad, &percent);
            report.battery = percent;
            rumble.push_back(Can(pad, SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN));
            light.push_back(Can(pad, SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN));
            found.push_back(std::move(report));
        }
        std::lock_guard lock(mutex);
        pads = std::move(found);
        canRumble = std::move(rumble);
        canLight = std::move(light);
    }

    void SdlDevices::ReportMotion(SDL_Gamepad* main) {
        const auto moving = [](const Slot& slot) {
            return slot.pad && (SDL_GamepadHasSensor(slot.pad, SDL_SENSOR_GYRO) ||
                                SDL_GamepadHasSensor(slot.pad, SDL_SENSOR_ACCEL));
        };
        Slot* source = nullptr;
        for (Slot& slot : slots)
            if (moving(slot) && (!source || (main && slot.id == SDL_GetGamepadID(main))))
                source = &slot;
        MotionReport report;
        if (source) {
            motionOpen = true;
            if (!source->sensors) {
                source->sensors = true;
                SDL_SetGamepadSensorEnabled(source->pad, SDL_SENSOR_GYRO, true);
                SDL_SetGamepadSensorEnabled(source->pad, SDL_SENSOR_ACCEL, true);
            }
            const bool turned = SDL_GetGamepadSensorData(source->pad, SDL_SENSOR_GYRO, report.gyro.data(), 3);
            const bool moved =
                SDL_GetGamepadSensorData(source->pad, SDL_SENSOR_ACCEL, report.accel.data(), 3);
            report.available = turned || moved;
        } else {
            if (!motionOpen) {
                motionOpen = true;
                if (SDL_InitSubSystem(SDL_INIT_SENSOR)) {
                    int count = 0;
                    if (SDL_SensorID* ids = SDL_GetSensors(&count)) {
                        for (int i = 0; i < count; ++i) {
                            const auto type = SDL_GetSensorTypeForID(ids[i]);
                            if (type == SDL_SENSOR_GYRO && !gyro)
                                gyro = SDL_OpenSensor(ids[i]);
                            else if (type == SDL_SENSOR_ACCEL && !accel)
                                accel = SDL_OpenSensor(ids[i]);
                        }
                        SDL_free(ids);
                    }
                    if (!gyro && !accel)
                        SDL_QuitSubSystem(SDL_INIT_SENSOR);
                }
            }
            const bool turned = gyro && SDL_GetSensorData(gyro, report.gyro.data(), 3);
            const bool moved = accel && SDL_GetSensorData(accel, report.accel.data(), 3);
            report.available = turned || moved;
        }
        std::lock_guard lock(mutex);
        motion = report;
    }

    void SdlDevices::CloseMotion() {
        if (!motionOpen)
            return;
        motionOpen = false;
        for (Slot& slot : slots)
            if (slot.sensors) {
                slot.sensors = false;
                SDL_SetGamepadSensorEnabled(slot.pad, SDL_SENSOR_GYRO, false);
                SDL_SetGamepadSensorEnabled(slot.pad, SDL_SENSOR_ACCEL, false);
            }
        if (gyro || accel) {
            if (gyro)
                SDL_CloseSensor(gyro);
            if (accel)
                SDL_CloseSensor(accel);
            gyro = accel = nullptr;
            SDL_QuitSubSystem(SDL_INIT_SENSOR);
        }
        std::lock_guard lock(mutex);
        motion = {};
    }

    void SdlDevices::SendAxes(Input& input, SDL_Gamepad* main) {
        const auto now = Clock::now();
        if (now < nextAxes)
            return;
        nextAxes = now + kAxisPause;
        for (size_t i = 0; i < slots.size(); ++i) {
            Slot& slot = slots[i];
            if (!slot.pad)
                continue;
            for (int axis = 0; axis < static_cast<int>(slot.sent.size()); ++axis) {
                float& sent = slot.sent[static_cast<size_t>(axis)];
                const float value = Axis(slot.pad, axis);
                if (std::fabs(value - sent) < 0.002f && (value != 0.0f || sent == 0.0f))
                    continue;
                sent = value;
                InputEvent event{InputEvent::PadAxis, axis, value, 0};
                event.device = static_cast<int>(i);
                event.y = main && slot.id == SDL_GetGamepadID(main) ? 1.0f : 0.0f;
                input.OnPadReport(event);
            }
        }
    }

    void SdlDevices::Pump(SDL_Window* window, SDL_Gamepad* main, Input* input,
                          const display::Metrics& metrics) {
        target = window;
        if (metrics.Valid()) {
            windowPerPixelX = 1.0f / metrics.X(1.0f);
            windowPerPixelY = 1.0f / metrics.Y(1.0f);
        }
        if (hasWork.exchange(false, std::memory_order_acquire)) {
            std::vector<std::function<void()>> tasks;
            {
                std::lock_guard lock(mutex);
                tasks.swap(work);
            }
            for (const auto& task : tasks)
                task();
        }
        const bool watched = input && input->PadsWatched();
        const bool wantsPads = watched || padsAsked.Lately(), wantsMotion = motionAsked.Lately(),
                   wantsText = textAsked.Lately();
        if (wantsPads) {
            OpenPads(main);
            ReportPads();
            if (watched)
                SendAxes(*input, main);
        } else if (padsOpen) {
            CloseMotion();
            for (Slot& slot : slots)
                if (slot.pad)
                    SDL_CloseGamepad(slot.pad);
            slots.clear();
            padsOpen = false;
            std::lock_guard lock(mutex);
            pads.clear();
        }
        if (wantsMotion)
            ReportMotion(main);
        else
            CloseMotion();
        const bool known = pumping;
        if (known && !wantsPads && !wantsMotion && !wantsText)
            return;
        {
            std::lock_guard lock(mutex);
            pumping = true;
            pointerSupported = window != nullptr;
            text.supported = SDL_HasScreenKeyboardSupport();
            text.visible = window && SDL_ScreenKeyboardShown(window);
            if (window && !SDL_TextInputActive(window))
                text.composing.clear();
            ++round;
        }
        fresh.notify_all();
    }

    void SdlDevices::Close() {
        CloseMotion();
        for (Slot& slot : slots)
            if (slot.pad)
                SDL_CloseGamepad(slot.pad);
        slots.clear();
        if (cursor)
            SDL_DestroyCursor(cursor);
        cursor = nullptr;
        std::lock_guard lock(mutex);
        pumping = false;
        pads.clear();
    }
}

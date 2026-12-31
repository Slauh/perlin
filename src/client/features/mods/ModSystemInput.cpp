#include "client/features/mods/ModHudLogic.hpp"
#include "client/features/mods/ModSystemState.hpp"

#include <cmath>

namespace perlin::mods {
    namespace {
        using abi::Event;
        using abi::Op;
        using abi::Status;
        using Hooks = InputManager::PluginHooks;

        constexpr double kInputBudgetMs = 20.0;
        constexpr std::array kInputEvents{Event::ActionPressed, Event::ScreenKey, Event::WheelInput,
                                          Event::GamepadInput, Event::TouchInput};

        template <class Payload> bool Ask(ModHost& host, Event event, const Payload& payload) {
            abi::Writer w;
            w.write(payload);
            return host.deps.manager.Dispatch(event, w, kInputBudgetMs);
        }

        abi::Screen OpenScreen(const ModHost& host) {
            const auto screen = host.CurrentScreen();
            if (screen == abi::Screen::None && !host.modLive && host.deps.input.TextMode())
                return abi::Screen::Menu;
            return screen;
        }

        std::shared_ptr<const Hooks> MakeHooks(ModHost& host, uint32_t wanted) {
            auto hooks = std::make_shared<Hooks>();
            const auto wants = [&](Event event) {
                return (wanted >> (std::ranges::find(kInputEvents, event) - kInputEvents.begin())) & 1u;
            };
            if (wants(Event::ActionPressed))
                hooks->action = [&host](Action action, const Binding& binding, bool down, bool inScreen) {
                    return Ask(
                        host, Event::ActionPressed,
                        abi::EventActionPressed{ActionId(action), down, inScreen, binding.Serialize()});
                };
            if (wants(Event::ScreenKey))
                hooks->screen = [&host](const InputEvent& event) {
                    if (host.deps.chat.IsOpen() && hud_logic::AsksPassword(host.deps.chat.Input()))
                        return false;
                    const bool mouse =
                        event.type == InputEvent::MouseDown || event.type == InputEvent::MouseUp;
                    const Input& input = host.deps.input;
                    abi::EventScreenKey out;
                    out.screen = OpenScreen(host);
                    out.key = mouse ? 0 : event.key;
                    out.button = mouse ? event.key : -1;
                    out.down = event.type != InputEvent::KeyUp && event.type != InputEvent::MouseUp;
                    out.repeat = event.type == InputEvent::KeyRepeat;
                    out.ctrl = event.ctrl;
                    out.shift = event.shift;
                    out.alt = input.IsKeyDown(Key::Alt);
                    out.x = input.MouseX();
                    out.y = input.MouseY();
                    return Ask(host, Event::ScreenKey, out);
                };
            if (wants(Event::WheelInput))
                hooks->wheel = [&host](float dx, float dy) {
                    const Input& input = host.deps.input;
                    return Ask(host, Event::WheelInput,
                               abi::EventWheelInput{input.TextMode(), OpenScreen(host), dx, dy,
                                                    input.MouseX(), input.MouseY()});
                };
            if (wants(Event::GamepadInput))
                hooks->pad = [&host](int device, int button, int axis, bool down, float value) {
                    return Ask(host, Event::GamepadInput,
                               abi::EventGamepadInput{device, button, axis, down, value});
                };
            if (wants(Event::TouchInput))
                hooks->finger = [&host](const FingerEvent& finger) {
                    const int phase = finger.phase == FingerEvent::Phase::Down   ? 0
                                      : finger.phase == FingerEvent::Phase::Move ? 1
                                                                                 : 2;
                    return Ask(
                        host, Event::TouchInput,
                        abi::EventTouchInput{
                            {static_cast<uint64_t>(finger.id), finger.x, finger.y, finger.pressure}, phase});
                };
            return hooks;
        }

        // Ends holds that no plugin asks for any more.
        void Release(ModHost& host, const std::map<Action, ModHost::TimePoint>& gone) {
            for (const auto& [action, until] : gone) {
                ModHost::TimePoint rest{};
                for (const auto& [plugin, actions] : host.systemArea->held)
                    if (const auto it = actions.find(action); it != actions.end())
                        rest = std::max(rest, it->second);
                host.deps.inputManager.HoldButton(action, rest);
            }
        }
    }

    std::optional<Action> ParseAction(std::string_view name) {
        for (size_t i = 0; i < kActionCount; ++i) {
            const auto action = static_cast<Action>(i);
            const std::string_view id = ActionId(action);
            if (name == id || (id.starts_with("key.") && name == id.substr(4)))
                return action;
        }
        return std::nullopt;
    }

    void SetupSystemInput(ModHost& host) {
        host.scope.Register(Op::ActionConsume, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ActionConsumeRequest>();
            if (!NoArguments(r) || q.ticks < 0)
                return Status::BadArguments;
            const auto action = ParseAction(q.action);
            if (!action)
                return Status::NotFound;
            std::lock_guard lock(host.systemArea->mutex);
            auto& mine = host.systemArea->consumed[ctx.plugin];
            if (q.ticks)
                mine[*action] = LeaseEnd(q.ticks);
            else
                mine.erase(*action);
            return Status::Ok;
        });

        host.scope.Register(Op::ActionPress, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ActionPressRequest>();
            if (!NoArguments(r) || q.ticks < 0)
                return Status::BadArguments;
            const auto action = ParseAction(q.action);
            if (!action)
                return Status::NotFound;
            std::lock_guard lock(host.systemArea->mutex);
            auto& mine = host.systemArea->held[ctx.plugin];
            if (!q.ticks) {
                if (mine.erase(*action))
                    Release(host, {{*action, {}}});
                return Status::Ok;
            }
            // The hold itself runs in real time.
            const auto until = ModHost::Clock::now() + kHostTick * std::min(q.ticks, kMaxOverlayTicks);
            mine[*action] = until;
            host.deps.inputManager.HoldButton(*action, until);
            return Status::Ok;
        });

        host.scope.Register(Op::MoveInputSet, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::MoveInputSetRequest>();
            if (!NoArguments(r) || q.ticks < 0 || !std::isfinite(q.input.forward) ||
                !std::isfinite(q.input.strafe))
                return Status::BadArguments;
            if (q.input.active && (!host.modLive || !host.modLive->Connection().InGame()))
                return Status::Unavailable;
            std::lock_guard lock(host.systemArea->mutex);
            auto& steering = host.systemArea->steering;
            std::erase_if(steering, [&](const auto& entry) {
                return entry.plugin == ctx.plugin;
            });
            if (q.input.active)
                steering.push_back(
                    {ctx.plugin,
                     {{std::clamp(q.input.strafe, -1.0f, 1.0f), std::clamp(q.input.forward, -1.0f, 1.0f)},
                      q.input.jump,
                      q.input.sneak,
                      q.input.sprint},
                     LeaseEnd(q.ticks)});
            return Status::Ok;
        });

        host.scope.Register(Op::MoveInputGet, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!NoArguments(r))
                return Status::BadArguments;
            if (!host.modLive || !host.modLive->Connection().InGame())
                return Status::Unavailable;
            const InputManager& input = host.deps.inputManager;
            const MoveCommand move = input.DeviceMove();
            w.write(
                abi::MoveInputGetResponse{{!input.Blocked() && !host.deps.input.TextMode(), move.axes.forward,
                                           move.axes.strafe, move.jump, move.sneak, move.sprint}});
            return Status::Ok;
        });
    }

    void PumpSystemInput(ModHost& host) {
        auto& state = *host.systemArea;
        InputManager& input = host.deps.inputManager;
        uint32_t wanted = 0;
        for (size_t i = 0; i < kInputEvents.size(); ++i)
            if (host.deps.manager.Wants(kInputEvents[i]))
                wanted |= 1u << i;
        if (wanted != state.watched) {
            state.watched = wanted;
            input.SetPluginHooks(wanted ? MakeHooks(host, wanted) : nullptr);
        }
        std::lock_guard lock(state.mutex);
        const auto now = OverrideNow();
        std::bitset<kActionCount> kept;
        for (auto& [plugin, actions] : state.consumed) {
            std::erase_if(actions, [&](const auto& entry) {
                return entry.second <= now;
            });
            for (const auto& [action, until] : actions)
                kept.set(static_cast<size_t>(action));
        }
        input.SetConsumedActions(kept);
        std::erase_if(state.steering, [&](const auto& entry) {
            return entry.until <= now || !host.modLive;
        });
        input.SetMoveCommand(state.steering.empty() ? std::nullopt
                                                    : std::optional(state.steering.back().command));
    }

    void DropSystemInput(ModHost& host, const std::string& plugin) {
        auto& state = *host.systemArea;
        std::lock_guard lock(state.mutex);
        state.consumed.erase(plugin);
        if (const auto held = state.held.extract(plugin))
            Release(host, held.mapped());
        std::erase_if(state.steering, [&](const auto& entry) {
            return entry.plugin == plugin;
        });
    }
}

namespace perlin {
    bool ModHost::WantsTextInput() const {
        if (!systemArea)
            return false;
        std::lock_guard lock(systemArea->mutex);
        return !systemArea->fields.empty();
    }
}

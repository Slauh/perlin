#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/mods/PresentationOverrides.hpp"
#include "client/systems/mods/ModManager.hpp"
#include "client/systems/actor/Molang.hpp"
#include <algorithm>
#include <array>
#include <set>
#include <chrono>
#include <span>
#include "client/ui/Hud.hpp"
#include "client/ui/UiBackend.hpp"
#include <cmath>

namespace perlin {
    void ModHost::RegisterExtendedAccess() {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;
        scope.Register(Op::GameRuntimeGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::GameRuntimeGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FramePolicyGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FramePolicyGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BenchmarkPresets, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BenchmarkPresets, r, w) : Status::Unavailable;
        });
        scope.Register(Op::PackStackGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::PackStackGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookDraftRead, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookDraftRead, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookSign, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookSign, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FormFieldOptions, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormFieldOptions, r, w) : Status::Unavailable;
        });
        scope.Register(Op::UpdateStatusGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::UpdateStatusGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::UpdateChoicesGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::UpdateChoicesGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::GpuFrameTrace, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::GpuFrameTrace, r, w) : Status::Unavailable;
        });
        scope.Register(Op::SceneStateGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::SceneStateGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::ClientAlternatesSet, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientAlternatesSetRequest>();
            if (!r.Ok() || r.Remaining() || q.bindings.size() > 8)
                return Status::BadArguments;
            std::vector<Binding> keys;
            for (const auto& name : q.bindings) {
                if (name.empty() || name.size() > 128)
                    return Status::BadArguments;
                const auto key = Binding::Parse(name);
                if (key.device == Binding::Device::None || key.Serialize() != name ||
                    std::ranges::contains(keys, key))
                    return Status::BadArguments;
                keys.push_back(key);
            }
            for (size_t i = 0; i < kActionCount; ++i)
                if (q.action == ActionId(static_cast<Action>(i))) {
                    deps.options.alternateKeys[i] = std::move(keys);
                    if (!saveOptionsAt)
                        saveOptionsAt = Clock::now() + std::chrono::seconds(1);
                    return Status::Ok;
                }
            return Status::NotFound;
        });
        scope.Register(Op::ClientAlternatesGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientAlternatesGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            for (size_t i = 0; i < kActionCount; ++i)
                if (q.action == ActionId(static_cast<Action>(i))) {
                    abi::ClientAlternatesGetResponse out;
                    for (const auto& key : deps.options.alternateKeys[i])
                        out.bindings.push_back(key.Serialize());
                    w.write(out);
                    return Status::Ok;
                }
            return Status::NotFound;
        });
        scope.Register(Op::ClientMapList, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            abi::ClientMapListResponse out;
            for (const auto& [id, map] : modLive->ServerUi().maps)
                out.maps.push_back({id, map.width, map.height, map.revision, map.locked});
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::ClientMapRegion, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientMapRegionRequest>();
            if (!r.Ok() || r.Remaining() || q.x < 0 || q.y < 0 || q.width <= 0 || q.height <= 0 ||
                int64_t(q.width) * q.height > 262144)
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto* map = modLive->ServerUi().Map(q.id);
            if (!map)
                return Status::NotFound;
            if (map->width <= 0 || map->height <= 0 || q.x > map->width - q.width ||
                q.y > map->height - q.height || uint64_t(map->width) * map->height > map->pixels.size())
                return Status::BadArguments;
            abi::ClientMapRegionResponse out;
            out.revision = map->revision;
            out.pixels.reserve(size_t(q.width) * q.height);
            for (int i = 0; i < q.height; i++) {
                const auto first = map->pixels.begin() + size_t(q.y + i) * map->width + q.x;
                out.pixels.insert(out.pixels.end(), first, first + q.width);
            }
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::MixerMonitorRead, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::MixerMonitorReadRequest>();
            if (!r.Ok() || r.Remaining() || q.frames > 4096)
                return Status::BadArguments;
            abi::MixerMonitorReadResponse out;
            deps.audioEngine.ReadMonitor(q.frames, out.rate, out.sequence, out.stereo);
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::ActorWatchSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto q = r.read<abi::ActorWatchSetRequest>();
            if (!r.Ok() || r.Remaining() || q.names.size() > 64)
                return Status::BadArguments;
            if (q.names.empty()) {
                std::lock_guard lock(modRev2.mutex);
                modRev2.watches.erase(ctx.plugin);
                return Status::Ok;
            }
            if (!modLive)
                return Status::Unavailable;
            std::set<std::string> seen;
            for (const auto& name : q.names)
                if (name.empty() || name.size() > 96 ||
                    name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                    !seen.insert(name).second)
                    return Status::BadArguments;
            auto watch = std::make_shared<entity::EntityRenderer::FrameIn::VariableWatch>();
            watch->world = modLive->World().Serial();
            watch->actor = q.actor == modLive->Movement().RuntimeId() ? 0 : q.actor;
            watch->names = std::move(q.names);
            std::lock_guard lock(modRev2.mutex);
            modRev2.watches[ctx.plugin] = std::move(watch);
            return Status::Ok;
        });
        scope.Register(Op::ActorWatchGet, [this](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            std::shared_ptr<entity::EntityRenderer::FrameIn::VariableWatch> watch;
            {
                std::lock_guard lock(modRev2.mutex);
                auto it = modRev2.watches.find(ctx.plugin);
                if (it == modRev2.watches.end() || it->second->world != modLive->World().Serial())
                    return Status::NotFound;
                watch = it->second;
            }
            abi::ActorWatchGetResponse out;
            {
                std::lock_guard lock(watch->mutex);
                out.actor = watch->actor;
                out.sequence = watch->sequence;
                for (const auto& [name, value] : watch->values)
                    out.variables.push_back({name, value});
            }
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::ClientBindMany, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientBindManyRequest>();
            if (!r.Ok() || r.Remaining() || q.binding.empty() || q.binding.size() > 128 ||
                q.actions.empty() || q.actions.size() > kActionCount)
                return Status::BadArguments;
            const auto key = Binding::Parse(q.binding);
            if (key.device == Binding::Device::None || key.Serialize() != q.binding)
                return Status::BadArguments;
            std::array<bool, kActionCount> selected{};
            for (const auto& name : q.actions) {
                size_t i = 0;
                while (i < kActionCount && name != ActionId(static_cast<Action>(i)))
                    ++i;
                if (i == kActionCount)
                    return Status::NotFound;
                if (selected[i])
                    return Status::BadArguments;
                selected[i] = true;
            }
            for (size_t i = 0; i < kActionCount; ++i) {
                if (!selected[i])
                    continue;
                if (key.device == Binding::Device::Gamepad)
                    deps.options.SetPadKey(static_cast<Action>(i), key);
                else
                    deps.options.SetKey(static_cast<Action>(i), key);
            }
            if (!saveOptionsAt)
                saveOptionsAt = Clock::now() + std::chrono::seconds(1);
            return Status::Ok;
        });
        scope.Register(Op::ClientBoundActions, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            auto q = r.read<abi::ClientBoundActionsRequest>();
            if (!r.Ok() || r.Remaining() || q.binding.empty() || q.binding.size() > 128)
                return Status::BadArguments;
            const auto key = Binding::Parse(q.binding);
            if (key.device == Binding::Device::None || key.Serialize() != q.binding)
                return Status::BadArguments;
            abi::ClientBoundActionsResponse result;
            for (size_t i = 0; i < kActionCount; ++i) {
                auto action = static_cast<Action>(i);
                if ((key.device == Binding::Device::Gamepad ? deps.options.GetPadKey(action)
                                                            : deps.options.GetKey(action)) == key ||
                    deps.options.HasAlternate(action, key))
                    result.actions.emplace_back(ActionId(action));
            }
            w.write(result);
            return Status::Ok;
        });
        scope.Register(Op::WidgetStylesSet, [](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto q = r.read<abi::WidgetStylesSetRequest>();
            if (!r.Ok() || r.Remaining() || q.styles.size() > 128)
                return Status::BadArguments;
            mods::WidgetOverrides::Rules rules;
            for (auto& v : q.styles) {
                if (v.id.empty() || v.id.size() > 256 || v.text.size() > 1024 ||
                    !(std::abs(v.dx) <= 8192 && std::abs(v.dy) <= 8192 && v.width >= 0 && v.width <= 8192 &&
                      v.height >= 0 && v.height <= 8192 && v.fontSize >= 0 && v.fontSize <= 256) ||
                    (v.theme != "*" && !std::ranges::contains(mods::kSceneThemes, v.theme)) ||
                    (!v.align.empty() && v.align != "left" && v.align != "center" && v.align != "right") ||
                    (!v.color.empty() &&
                     ((v.color.size() != 7 && v.color.size() != 9) || v.color[0] != '#' ||
                      v.color.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)))
                    return Status::BadArguments;
                rules.push_back({std::move(v.theme), std::move(v.id), v.hidden, v.dx, v.dy, std::move(v.text),
                                 v.width, v.height, v.fontSize, std::move(v.color), std::move(v.align)});
            }
            mods::PresentationOverrides::Get().SetWidgets(ctx.plugin, std::move(rules));
            return Status::Ok;
        });
        scope.Register(Op::WidgetThemeGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            auto q = r.read<abi::WidgetThemeGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modHud)
                return Status::Unavailable;
            auto theme =
                (q.overlay ? modHud->Overlay().OverlayDocument() : modHud->LastDocument()).scene.theme;
            w.write(abi::WidgetThemeGetResponse{std::string(mods::kSceneThemes[static_cast<size_t>(theme)])});
            return Status::Ok;
        });
        scope.Register(Op::AudioVoiceInspect, [this](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            auto q = r.read<abi::AudioVoiceInspectRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            std::lock_guard lock(extension.mutex);
            auto it = extension.voices.find(ctx.plugin);
            if (it == extension.voices.end() || !it->second.contains(q.id))
                return Status::NotFound;
            auto v = deps.audioEngine.InspectVoice(q.id);
            if (!v || !v->pcm || v->pcm->rate <= 0)
                return Status::NotFound;
            w.write(abi::AudioVoiceInspectResponse{v->cursor / v->pcm->rate, v->pcm->Seconds(), v->volume,
                                                   v->pitch, v->scriptPaused, v->loop, v->positional,
                                                   v->position.x, v->position.y, v->position.z, v->range,
                                                   v->volumeFadeFrames > 0});
            return Status::Ok;
        });
        scope.Register(Op::AudioListenerGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            float yaw = 0;
            const auto pos = deps.audioEngine.ListenerPosition(yaw);
            w.write(abi::AudioListenerGetResponse{pos.x, pos.y, pos.z, yaw});
            return Status::Ok;
        });
        scope.Register(Op::RecipeInventoryMatch, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            auto q = r.read<abi::RecipeInventoryMatchRequest>();
            if (!r.Ok() || r.Remaining() || q.index < 0)
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            auto recipe = modLive->InspectRecipe(q.index);
            if (!recipe || q.cell >= recipe->cells.size())
                return Status::NotFound;
            const auto& inv = modLive->Carried().inventory;
            abi::RecipeInventoryMatchResponse out;
            int slot = 0;
            auto visit = [&](const auto& items) {
                for (const auto& item : items) {
                    if (std::ranges::any_of(recipe->cells[q.cell], [&](const auto& choice) {
                            return modLive->MatchesIngredient(choice, item);
                        }))
                        out.slots.push_back(slot);
                    ++slot;
                }
            };
            visit(inv.hotbar);
            visit(inv.main);
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::ActorClipStop, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            auto q = r.read<abi::ActorClipStopRequest>();
            if (!r.Ok() || r.Remaining() || !q.actor || q.animation.empty() || q.animation.size() > 256 ||
                q.controller.size() > 256)
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            auto count = modLive->Entities().StopServerClip(q.actor, modLive->Movement().RuntimeId(),
                                                            q.animation, q.controller);
            w.write(abi::ActorClipStopResponse{count});
            return Status::Ok;
        });
        scope.Register(Op::ActorVariablesSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto q = r.read<abi::ActorVariablesSetRequest>();
            if (!r.Ok() || r.Remaining() || q.ticks > 200 || q.variables.size() > 64)
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (q.actor == modLive->Movement().RuntimeId())
                q.actor = 0;
            const auto key = std::make_pair(ctx.plugin, q.actor);
            if (!q.ticks || q.variables.empty()) {
                std::lock_guard lock(modRev2.mutex);
                modRev2.variables.erase(key);
                return Status::Ok;
            }
            std::set<std::string> names;
            for (const auto& v : q.variables)
                if (!std::isfinite(v.value) || std::abs(v.value) > 1e9 || v.name.empty() ||
                    v.name.size() > 96 ||
                    v.name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                    !names.insert(v.name).second)
                    return Status::BadArguments;
            if (q.actor) {
                entity::Entity existing;
                if (!modLive->Entities().Find(q.actor, existing))
                    return Status::NotFound;
            }
            const auto until = mods::OverrideExpiry(static_cast<int32_t>(q.ticks));
            std::lock_guard lock(modRev2.mutex);
            if (modRev2.variables.size() >= 512 && !modRev2.variables.contains(key))
                return Status::Failed;
            modRev2.variables[key] = {until, modLive->World().Serial(), std::move(q.variables)};
            return Status::Ok;
        });
        scope.Register(Op::ActorVariablesGet, [this](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            auto q = r.read<abi::ActorVariablesGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (q.actor == modLive->Movement().RuntimeId())
                q.actor = 0;
            const auto now = mods::OverrideNow();
            abi::ActorVariablesGetResponse out;
            std::lock_guard lock(modRev2.mutex);
            auto it = modRev2.variables.find({ctx.plugin, q.actor});
            if (it != modRev2.variables.end() && it->second.world == modLive->World().Serial() &&
                now < it->second.until)
                out.variables = it->second.variables;
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::WorldClockGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto& world = modLive->World();
            abi::WorldClockGetResponse out;
            out.timeKnown = world.GetTime(out.day, out.dayTicks);
            out.totalKnown = world.GetTicks(out.ticks);
            out.transitioning = world.DimensionChanging();
            out.flat = world.Flat();
            out.hardcore = world.Hardcore();
            out.rain = world.RainTarget();
            out.thunder = world.ThunderTarget();
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::FormFocus, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormFocus, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FormFieldText, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormFieldText, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookDraftReplace, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookDraftReplace, r, w) : Status::Unavailable;
        });
        scope.Register(Op::WidgetTreeGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::WidgetTreeGetRequest>();
            if (!r.Ok() || r.Remaining() || !q.limit || q.limit > 512)
                return Status::BadArguments;
            if (!modHud)
                return Status::Unavailable;
            const auto& scene =
                (q.overlay ? modHud->Overlay().OverlayDocument() : modHud->LastDocument()).scene;
            abi::WidgetTreeGetResponse result;
            auto visit = [&](auto&& self, const auto& nodes, int32_t parent,
                             const std::string& group) -> void {
                for (const auto& node : nodes) {
                    const auto index = result.total++;
                    if (index >= q.offset && result.nodes.size() < q.limit)
                        result.nodes.push_back(
                            {parent, node.kind, node.id, group, node.x, node.y, node.w, node.h});
                    self(self, node.children, static_cast<int32_t>(index), group);
                }
            };
            visit(visit, scene.nodes, -1, {});
            for (const auto& [group, nodes] : scene.lists)
                visit(visit, nodes, -1, group);
            w.write(result);
            return Status::Ok;
        });
        scope.Register(Op::MolangEvaluate, [](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::MolangEvaluateRequest>();
            if (!r.Ok() || r.Remaining() || q.source.empty() || q.source.size() > 4096 ||
                q.inputs.size() > 128 || q.outputs.size() > 128)
                return Status::BadArguments;
            const auto valid = [](const std::string& name) {
                return !name.empty() && name.size() <= 96 &&
                       name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos;
            };
            molang::Scope state;
            state.random.Seed(q.seed);
            for (const auto& arg : q.inputs) {
                if (!valid(arg.name) || !std::isfinite(arg.value))
                    return Status::BadArguments;
                state.variables.SetNumber(molang::Intern(arg.name), arg.value);
            }
            for (const auto& name : q.outputs)
                if (!valid(name))
                    return Status::BadArguments;
            auto expression = molang::Expr::Parse(q.source);
            if (!expression || !expression->Ok())
                return Status::BadArguments;
            abi::MolangEvaluateResponse result;
            result.value = expression->Number(state);
            if (!std::isfinite(result.value))
                return Status::Failed;
            for (const auto& name : q.outputs) {
                const auto* value = state.variables.Find(molang::Intern(name));
                if (!value || !value->IsNumber() || !std::isfinite(value->n))
                    return Status::NotFound;
                result.variables.push_back({name, value->n});
            }
            w.write(result);
            return Status::Ok;
        });
        scope.Register(Op::TouchLayoutGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::TouchLayoutGetResponse out;
            for (const auto& [name, place] : deps.options.touchLayout)
                out.entries.push_back({name, place.x, place.y, place.scale, place.hidden});
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::TouchLayoutSet, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::TouchLayoutSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            static constexpr std::string_view names[] = {"jump",  "sneak",     "attack", "use", "sprint",
                                                         "pause", "chat",      "f5",     "f3",  "tab",
                                                         "f1",    "inventory", "stick"};
            if (q.entries.size() > std::size(names))
                return Status::BadArguments;
            std::map<std::string, TouchPlace> next;
            const auto coordinate = [](float v) {
                return v == -1 || (v >= 0 && v <= 1);
            };
            for (const auto& e : q.entries) {
                if (!std::ranges::contains(names, e.name) || !coordinate(e.x) || !coordinate(e.y) ||
                    !(e.scale >= 0.4f && e.scale <= 2.5f) ||
                    !next.emplace(e.name, TouchPlace{e.x, e.y, e.scale, e.hidden}).second)
                    return Status::BadArguments;
            }
            deps.options.touchLayout = std::move(next);
            if (!saveOptionsAt)
                saveOptionsAt = Clock::now() + std::chrono::seconds(1);
            return Status::Ok;
        });
        scope.Register(Op::InventoryReceipts, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::InventoryReceiptsRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            abi::InventoryReceiptsResponse out;
            const auto& state = modLive->Carried();
            auto cursor = std::max(q.after, state.sequence > state.receipts.size()
                                                ? state.sequence - state.receipts.size()
                                                : uint64_t{0});
            while (cursor < state.sequence) {
                const auto& entry = state.receipts[cursor % state.receipts.size()];
                out.entries.push_back(
                    {entry.sequence, entry.transaction, entry.window, entry.accepted, entry.status});
                ++cursor;
            }
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::RecipeInspect, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::RecipeInspectRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (q.index < 0)
                return Status::BadArguments;
            const auto detail = modLive->InspectRecipe(q.index);
            if (!detail)
                return Status::NotFound;
            abi::RecipeDetail out;
            out.id = detail->id;
            out.kind = detail->kind;
            out.width = detail->width;
            out.height = detail->height;
            for (const auto& choices : detail->cells) {
                auto& cell = out.cells.emplace_back();
                for (const auto& choice : choices)
                    cell.choices.push_back({choice.name, choice.tag, choice.meta, choice.count});
            }
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::FormValues, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormValues, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FormEditField, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormEditField, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FormSubmit, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormSubmit, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FormPress, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FormPress, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookEditState, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookEditState, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookPageSet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookPageSet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookSave, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookSave, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BookStep, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BookStep, r, w) : Status::Unavailable;
        });
        scope.Register(Op::FrameTraceRead, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::FrameTraceRead, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BenchmarkStart, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BenchmarkStart, r, w) : Status::Unavailable;
        });
        scope.Register(Op::BenchmarkGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::BenchmarkGet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::LocalWorldStatus, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::LocalWorldStatus, r, w) : Status::Unavailable;
        });
        scope.Register(Op::LocalWorldPause, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::LocalWorldPause, r, w) : Status::Unavailable;
        });
        scope.Register(Op::LocalWorldCommand, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::LocalWorldCommand, r, w) : Status::Unavailable;
        });
        scope.Register(Op::InstalledPacks, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::InstalledPacks, r, w) : Status::Unavailable;
        });
        scope.Register(Op::PackStackSet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::PackStackSet, r, w) : Status::Unavailable;
        });
        scope.Register(Op::ActorClips, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ActorClipsRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            abi::ActorClipsResponse out;
            entity::ServerAnimations clips;
            if (q.actor == modLive->Movement().RuntimeId())
                clips = modLive->Entities().LocalServerAnimations();
            else {
                entity::Entity e;
                if (!modLive->Entities().Find(q.actor, e))
                    return Status::NotFound;
                clips = e.serverAnimations;
            }
            for (const auto& clip : clips)
                if (clip)
                    out.clips.push_back(
                        {clip->animation, clip->controller, clip->nextState, clip->blendOutTime});
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::ActorClipPlay, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ActorClipPlayRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (!q.actor || q.clip.animation.empty() || q.clip.animation.size() > 256 ||
                q.clip.controller.size() > 256 || q.clip.nextState.size() > 256 ||
                q.stopExpression.size() > 1024 || !(q.clip.blendOut >= 0 && q.clip.blendOut <= 60))
                return Status::BadArguments;
            const auto local = modLive->Movement().RuntimeId();
            if (q.actor != local) {
                entity::Entity e;
                if (!modLive->Entities().Find(q.actor, e))
                    return Status::NotFound;
            }
            auto clip = std::make_shared<entity::ServerAnimation>();
            clip->animation = q.clip.animation;
            clip->controller = q.clip.controller;
            clip->nextState = q.clip.nextState;
            clip->blendOutTime = q.clip.blendOut;
            if (!q.stopExpression.empty()) {
                clip->stop = molang::Expr::Parse(q.stopExpression);
                if (!clip->stop || !clip->stop->Ok())
                    return Status::BadArguments;
            }
            modLive->Entities().PlayServerAnimation(std::span<const uint64_t>(&q.actor, 1), local, clip);
            return Status::Ok;
        });
        scope.Register(Op::AudioDeviceGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::AudioDeviceGetResponse out;
            out.open = deps.audioEngine.DeviceOpen();
            out.sampleRate = deps.audioEngine.SampleRate();
            out.active = deps.audioEngine.Active();
            const auto volumes = deps.audioEngine.EffectiveVolumes();
            for (int i = 0; i < audio::kCategoryCount; ++i) {
                const auto channel = static_cast<audio::Category>(i);
                out.channels.push_back({audio::CategoryName(channel), volumes.Get(channel)});
            }
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::AudioPlaying, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::AudioPlayingRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (q.name.empty() || q.name.size() > 512)
                return Status::BadArguments;
            w.boolean(deps.audioEngine.Playing(q.name));
            return Status::Ok;
        });
        scope.Register(Op::AudioVoiceFade, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::AudioVoiceFadeRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!(q.seconds >= 0 && q.seconds <= 600 && q.target >= 0 && q.target <= 1))
                return Status::BadArguments;
            std::lock_guard lock(extension.mutex);
            auto it = extension.voices.find(ctx.plugin);
            if (it == extension.voices.end() || !it->second.contains(q.id) || !deps.audioEngine.Active(q.id))
                return Status::NotFound;
            deps.audioEngine.FadeVolume(q.id, q.seconds, q.target);
            return Status::Ok;
        });
        scope.Register(Op::AudioVoicePause, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::AudioVoicePauseRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            std::lock_guard lock(extension.mutex);
            auto it = extension.voices.find(ctx.plugin);
            if (it == extension.voices.end() || !it->second.contains(q.id) || !deps.audioEngine.Active(q.id))
                return Status::NotFound;
            deps.audioEngine.SetScriptPaused(q.id, q.paused);
            return Status::Ok;
        });
    }
}

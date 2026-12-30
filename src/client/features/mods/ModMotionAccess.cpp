#include "client/features/mods/ModActorRules.hpp"
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModMotionRules.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/mods/ModManager.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <expected>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace perlin {
    using abi::Op;
    using abi::Status;
    using mods::CallContext;

    namespace {
        constexpr size_t kMostKeyframes = 4096, kMostShakes = 16, kMostBones = 128, kMostActors = 512;
        constexpr uint64_t kLongestPathMs = 24ull * 3600 * 1000;
        constexpr uint32_t kLongestShakeMs = 600'000;
        constexpr float kStrongestShake = 45.0f, kFastestShake = 60.0f, kUsualShake = 10.0f;
        constexpr double kFarthest = 3.0e7;
        // Sounds that never end keep others out, so there are few of them.
        constexpr size_t kMostEmitters = 16, kMostEmittersOfAll = 48;
        constexpr float kUsualRange = 16.0f;
        constexpr size_t kLongestTopic = 128, kMostTopics = 256;
        constexpr size_t kLargestMessage = 1u << 20, kMostPublished = 4096, kMostPublishedBytes = 16u << 20;
        // Sounds that wait for their data have a handle of another kind.
        constexpr uint64_t kNoVoice = uint64_t{1} << 63;

        template <class T> using Result = std::expected<T, Status>;

        bool Within(float value, float lowest, float highest) {
            return std::isfinite(value) && value >= lowest && value <= highest;
        }
        bool GoodPlace(double x, double y, double z) {
            return mods::Finite(x, y, z) && std::abs(x) <= kFarthest && std::abs(y) <= kFarthest &&
                   std::abs(z) <= kFarthest;
        }
        bool GoodCategory(abi::AudioCategory category) {
            const int number = static_cast<int>(category);
            return number >= 0 && number < audio::kCategoryCount;
        }

        // The local player is zero, whichever way a plugin names it.
        uint64_t KeyOf(const GameSession& live, uint64_t actor) {
            return actor == live.Movement().RuntimeId() ? 0 : actor;
        }
        bool Exists(const GameSession& live, uint64_t actor) {
            entity::Entity found;
            return actor == 0 || live.Entities().Find(actor, found);
        }
    }

    struct ModHost::ModMotionState {
        struct Path {
            uint64_t handle = 0;
            std::vector<mods::PathFrame> frames;
            bool loop = false, relative = false;
            TimePoint start;
        };
        struct Shake {
            std::string plugin;
            float intensity = 0, frequency = 0;
            double seconds = 0;
            TimePoint start;
        };
        struct Tint {
            glm::vec4 colour{1.0f};
            float emissive = 0;
        };
        struct Emitter {
            abi::SpatialEmitter want;
            uint64_t serial = 0; // of the sound; the same while only its place and strength change
            uint64_t voice = 0;
            float volume = 1, pitch = 1; // that the sound itself has
            TimePoint retry{};
        };
        using EmitterKey = std::pair<std::string, uint64_t>;

        // Taken after the mutexes of ModHooks and ModRev2. The manager is not called while it is held.
        std::mutex mutex;
        std::map<std::string, Path> paths; // one of each plugin, the newest is shown
        bool pathShown = false;
        std::vector<Shake> shakes;
        mods::OwnedValues<int, audio::DspSettings> dsp; // by category
        bool dspChanged = false;
        std::map<EmitterKey, Emitter> emitters;
        mods::OwnedValues<uint64_t, std::vector<entity::EntityRenderer::FrameIn::ModBone>> bones;
        mods::OwnedValues<uint64_t, Tint> tints;
        mods::OwnedValues<uint64_t, glm::vec3> scales;
        std::map<std::string, std::set<std::string>> topics;
        std::vector<abi::EventPluginBusMessage> published;
        size_t publishedBytes = 0;
        uint64_t nextHandle = 1, nextSerial = 1;

        // Only the main thread uses what follows.
        const GameSession* session = nullptr;
        uint64_t world = 0;

        void RegisterCamera(ModHost& host);
        void RegisterAudio(ModHost& host);
        void RegisterActors(ModHost& host);
        void RegisterBus(ModHost& host);
        void ShowDsp(audio::AudioEngine& engine);
        void PlayEmitters(ModHost& host, const GameSession& live);
        void Deliver(mods::ModManager& manager);
        void ForgetWorld(audio::AudioEngine& engine);
        // What to do with the value of one actor: false says that there is no such actor or world.
        template <class Value>
        Status SetActor(ModHost& host, mods::OwnedValues<uint64_t, Value>& values, const std::string& plugin,
                        uint64_t actor, std::optional<Value> value);
    };

    void ModHost::ModMotionState::RegisterCamera(ModHost& host) {
        host.scope.Handle<Op::CameraPathPlay>(
            [this, &host](CallContext& ctx, const abi::CameraPathPlayRequest& q) -> Result<uint64_t> {
                if (q.keyframes.empty() || q.keyframes.size() > kMostKeyframes)
                    return std::unexpected(Status::BadArguments);
                Path path;
                path.loop = q.loop;
                path.relative = q.relative;
                uint64_t last = 0;
                for (const abi::CameraKeyframe& k : q.keyframes) {
                    const auto ease = mods::EaseNamed(k.easing);
                    if (!ease || !GoodPlace(k.x, k.y, k.z) || !mods::Finite(k.yaw, k.pitch, k.roll) ||
                        !Within(k.pitch, -90, 90) || !Within(k.fov, 0, 170) || k.timeMs < last ||
                        k.timeMs > kLongestPathMs)
                        return std::unexpected(Status::BadArguments);
                    last = k.timeMs;
                    path.frames.push_back({static_cast<double>(k.timeMs) / 1000.0,
                                           {k.x, k.y, k.z},
                                           k.yaw,
                                           k.pitch,
                                           k.roll,
                                           k.fov,
                                           *ease});
                }
                if (!host.modLive)
                    return std::unexpected(Status::Unavailable);
                path.start = mods::OverrideNow();
                std::lock_guard lock(mutex);
                path.handle = nextHandle++;
                const uint64_t handle = path.handle;
                paths[ctx.plugin] = std::move(path);
                return handle;
            });
        host.scope.Handle<Op::CameraPathStop>([this](CallContext& ctx, const abi::CameraPathStopRequest& q) {
            std::lock_guard lock(mutex);
            const auto path = paths.find(ctx.plugin);
            if (path == paths.end() || path->second.handle != q.handle)
                return Status::NotFound;
            paths.erase(path);
            return Status::Ok;
        });
        host.scope.Handle<Op::CameraShake>([this, &host](CallContext& ctx, const abi::CameraShakeRequest& q) {
            if (!Within(q.intensity, 0, kStrongestShake) || !Within(q.frequency, 0, kFastestShake) ||
                q.durationMs > kLongestShakeMs)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            std::lock_guard lock(mutex);
            // Without strength or time it stops those of this plugin.
            if (q.intensity == 0 || q.durationMs == 0) {
                std::erase_if(shakes, [&](const Shake& s) {
                    return s.plugin == ctx.plugin;
                });
                return Status::Ok;
            }
            const auto mine = std::ranges::count(shakes, ctx.plugin, &Shake::plugin);
            if (static_cast<size_t>(mine) >= kMostShakes)
                shakes.erase(std::ranges::find(shakes, ctx.plugin, &Shake::plugin));
            shakes.push_back({ctx.plugin, q.intensity, q.frequency > 0 ? q.frequency : kUsualShake,
                              q.durationMs / 1000.0, mods::OverrideNow()});
            return Status::Ok;
        });
    }

    // Shows the path as a detached camera. The caller holds the mutex of ModRev2.
    void ModHost::FollowCameraPath(const glm::vec3& eye) {
        if (!motionArea)
            return;
        auto& state = *motionArea;
        const auto now = mods::OverrideNow();
        std::lock_guard lock(state.mutex);
        const std::pair<const std::string, ModMotionState::Path>* shown = nullptr;
        std::optional<mods::PathFrame> frame;
        for (auto it = state.paths.begin(); it != state.paths.end();) {
            const auto& path = it->second;
            const auto at = mods::PathAt(path.frames, std::chrono::duration<double>(now - path.start).count(),
                                         path.loop, deps.options.fov);
            if (!at) {
                it = state.paths.erase(it);
                continue;
            }
            if (!shown || path.handle > shown->second.handle) {
                shown = &*it;
                frame = at;
            }
            ++it;
        }
        if (!shown) {
            if (std::exchange(state.pathShown, false))
                modRev2.detachUntil = {};
            return;
        }
        state.pathShown = true;
        glm::dvec3 position = frame->position;
        if (shown->second.relative)
            position += glm::dvec3(eye) - glm::dvec3(0.0, static_cast<double>(deps.player.EyeOffset()), 0.0);
        abi::CameraDetachState camera;
        camera.mode = abi::CameraMode::Free;
        camera.x = position.x;
        camera.y = position.y;
        camera.z = position.z;
        camera.yaw = frame->yaw;
        camera.pitch = frame->pitch;
        camera.roll = frame->roll;
        camera.fov = frame->fov;
        camera.mouseLook = camera.keyFly = false;
        modRev2.detachPlugin = shown->first;
        modRev2.detach = camera;
        // Every frame renews it. It must not run out in a slow one.
        modRev2.detachUntil = mods::OverrideExpiry(now, mods::kMaxOverrideTicks);
    }

    void ModHost::ShakeModCamera(glm::mat4& viewEffect) {
        if (!motionArea)
            return;
        auto& state = *motionArea;
        std::lock_guard lock(state.mutex);
        if (state.shakes.empty())
            return;
        const auto now = mods::OverrideNow();
        glm::vec3 turn(0.0f);
        std::erase_if(state.shakes, [&](const ModMotionState::Shake& s) {
            const double seconds = std::chrono::duration<double>(now - s.start).count();
            turn += mods::ShakeAt(s.intensity, seconds, s.seconds, s.frequency);
            return seconds >= s.seconds;
        });
        glm::mat4 shake = glm::rotate(glm::mat4(1.0f), glm::radians(turn.z), glm::vec3(0, 0, 1));
        shake = glm::rotate(shake, glm::radians(turn.x), glm::vec3(1, 0, 0));
        shake = glm::rotate(shake, glm::radians(turn.y), glm::vec3(0, 1, 0));
        viewEffect = shake * viewEffect;
    }

    void ModHost::ModMotionState::RegisterAudio(ModHost& host) {
        host.scope.Handle<Op::AudioDspSet>([this](CallContext& ctx, const abi::AudioDspSetRequest& q) {
            const abi::AudioDspPreset& p = q.preset;
            if (!GoodCategory(q.category) || !Within(p.lowpassHz, 0, 96000) ||
                !Within(p.highpassHz, 0, 96000) || !Within(p.reverbWet, 0, 1) ||
                !Within(p.reverbDecay, 0, 20) || !Within(p.echoDelayMs, 0, audio::BusDsp::kLongestEchoMs) ||
                !Within(p.echoFeedback, 0, 1) || !(p.pitchShift == 0 || Within(p.pitchShift, 0.25f, 4)))
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            dsp.Set(ctx.plugin, static_cast<int>(q.category),
                    {p.lowpassHz, p.highpassHz, p.reverbWet, p.reverbDecay, p.echoDelayMs, p.echoFeedback,
                     p.pitchShift},
                    TimePoint::max());
            dspChanged = true;
            return Status::Ok;
        });
        host.scope.Handle<Op::AudioDspClear>([this](CallContext& ctx, const abi::AudioDspClearRequest& q) {
            if (!GoodCategory(q.category))
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            dspChanged |= dsp.Erase(ctx.plugin, static_cast<int>(q.category));
            return Status::Ok;
        });
        host.scope.Handle<Op::AudioEmitterSet>([this, &host](CallContext& ctx,
                                                             const abi::AudioEmitterSetRequest& q) {
            abi::SpatialEmitter want = q.emitter;
            if (want.sound.empty() || want.sound.size() > 128 || !GoodCategory(want.category) ||
                !GoodPlace(want.x, want.y, want.z) || !Within(want.volume, 0, 4) ||
                !Within(want.pitch, 0.01f, 4) || !Within(want.range, 0, 256))
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            if (!host.deps.sounds.KnownAsMusic(want.sound) ||
                (want.entity && !Exists(*host.modLive, KeyOf(*host.modLive, want.entity))))
                return Status::NotFound;
            if (want.range == 0)
                want.range = kUsualRange;
            std::lock_guard lock(mutex);
            const EmitterKey key{ctx.plugin, want.id};
            const auto old = emitters.find(key);
            if (old == emitters.end()) {
                const auto mine = std::ranges::count_if(emitters, [&](const auto& e) {
                    return e.first.first == ctx.plugin;
                });
                if (static_cast<size_t>(mine) >= kMostEmitters || emitters.size() >= kMostEmittersOfAll)
                    return Status::Failed;
            } else if (const auto& now = old->second.want;
                       now.sound == want.sound && now.category == want.category && now.loop == want.loop) {
                old->second.want = std::move(want);
                return Status::Ok;
            } else if (old->second.voice) {
                host.deps.audioEngine.Stop(old->second.voice);
            }
            emitters[key] = {.want = std::move(want), .serial = nextSerial++};
            return Status::Ok;
        });
        host.scope.Handle<Op::AudioEmitterRemove>(
            [this, &host](CallContext& ctx, const abi::AudioEmitterRemoveRequest& q) {
                std::lock_guard lock(mutex);
                const auto found = emitters.find({ctx.plugin, q.id});
                if (found == emitters.end())
                    return Status::NotFound;
                if (found->second.voice)
                    host.deps.audioEngine.Stop(found->second.voice);
                emitters.erase(found);
                return Status::Ok;
            });
    }

    void ModHost::ModMotionState::ShowDsp(audio::AudioEngine& engine) {
        std::lock_guard lock(mutex);
        if (!std::exchange(dspChanged, false))
            return;
        for (int category = 0; category < audio::kCategoryCount; ++category) {
            const auto* settings = dsp.Find(category);
            engine.SetDsp(static_cast<audio::Category>(category),
                          settings ? std::optional(*settings) : std::nullopt);
        }
    }

    void ModHost::ModMotionState::PlayEmitters(ModHost& host, const GameSession& live) {
        auto& engine = host.deps.audioEngine;
        const auto now = Clock::now();
        const auto place = [&](const abi::SpatialEmitter& e) -> std::optional<glm::dvec3> {
            const glm::dvec3 offset(e.x, e.y, e.z);
            if (!e.entity)
                return offset;
            if (KeyOf(live, e.entity) == 0) {
                const auto& own = host.deps.player.State();
                return offset + glm::dvec3(own.x, own.y, own.z);
            }
            entity::Entity actor;
            return live.Entities().Find(e.entity, actor) ? std::optional(offset + actor.pos) : std::nullopt;
        };
        struct Start {
            EmitterKey key;
            uint64_t serial;
            abi::SpatialEmitter want;
            glm::dvec3 at;
        };
        std::vector<Start> starts;
        {
            std::lock_guard lock(mutex);
            for (auto it = emitters.begin(); it != emitters.end();) {
                auto& [key, e] = *it;
                const auto at = place(e.want);
                if (e.voice) {
                    // The actor may come back. Until then nothing is heard.
                    const bool playing = engine.UpdateVoice(
                        e.voice, e.volume * e.want.volume, std::clamp(e.pitch * e.want.pitch, 0.01f, 4.0f),
                        !at, true, at.value_or(glm::dvec3(0.0)), e.want.range);
                    if (!playing && !e.want.loop) {
                        it = emitters.erase(it);
                        continue;
                    }
                    if (!playing)
                        e.voice = 0;
                }
                if (!e.voice && at && now >= e.retry) {
                    e.retry = now + std::chrono::seconds(1);
                    starts.push_back({key, e.serial, e.want, *at});
                }
                ++it;
            }
        }
        // Without the lock: a new sound asks the plugins about itself.
        for (const Start& start : starts) {
            audio::PlaybackOptions playback;
            playback.loopCount = start.want.loop ? -1 : 0;
            playback.distinct = playback.bypassRangeCheck = playback.immediate = true;
            playback.category = static_cast<audio::Category>(start.want.category);
            uint64_t voice =
                host.deps.sounds.PlayNamed(start.want.sound, start.at, 1.0f, 1.0f, true, playback);
            if (voice & kNoVoice)
                voice = 0;
            const auto started = voice ? engine.InspectVoice(voice) : std::nullopt;
            std::lock_guard lock(mutex);
            const auto found = emitters.find(start.key);
            if (found == emitters.end() || found->second.serial != start.serial) {
                if (voice)
                    engine.Stop(voice);
                continue;
            }
            if (!started) {
                // Something kept it from starting. A sound that is played once does not wait for that.
                if (!start.want.loop)
                    emitters.erase(found);
                continue;
            }
            auto& e = found->second;
            e.voice = voice;
            e.volume = started->volume;
            e.pitch = started->pitch;
            engine.UpdateVoice(voice, e.volume * e.want.volume,
                               std::clamp(e.pitch * e.want.pitch, 0.01f, 4.0f), false, true, start.at,
                               e.want.range);
        }
    }

    template <class Value>
    Status ModHost::ModMotionState::SetActor(ModHost& host, mods::OwnedValues<uint64_t, Value>& values,
                                             const std::string& plugin, uint64_t actor,
                                             std::optional<Value> value) {
        if (!host.modLive)
            return Status::Unavailable;
        const uint64_t key = KeyOf(*host.modLive, actor);
        if (value && !Exists(*host.modLive, key))
            return Status::NotFound;
        std::lock_guard lock(mutex);
        if (!value) {
            values.Erase(plugin, key);
            return Status::Ok;
        }
        if (!values.Has(plugin, key) && values.Count(plugin) >= kMostActors)
            return Status::Failed;
        values.Set(plugin, key, std::move(*value), TimePoint::max());
        return Status::Ok;
    }

    void ModHost::ModMotionState::RegisterActors(ModHost& host) {
        using Bones = std::vector<entity::EntityRenderer::FrameIn::ModBone>;
        host.scope.Handle<Op::ActorBoneOverrideSet>(
            [this, &host](CallContext& ctx, const abi::ActorBoneOverrideSetRequest& q) {
                if (q.bones.size() > kMostBones)
                    return Status::BadArguments;
                Bones out;
                for (const abi::BoneTransform& b : q.bones) {
                    if (b.bone.empty() || b.bone.size() > 64)
                        return Status::BadArguments;
                    for (const float v : {b.tx, b.ty, b.tz, b.rx, b.ry, b.rz, b.sx, b.sy, b.sz})
                        if (!Within(v, -100000, 100000))
                            return Status::BadArguments;
                    auto& bone = out.emplace_back();
                    bone.bone = b.bone;
                    for (char& c : bone.bone)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    bone.replace = true;
                    bone.position = {b.tx, b.ty, b.tz};
                    bone.rotation = {b.rx, b.ry, b.rz};
                    // A plugin that sets no scale sends zeros. It does not want the bone to vanish.
                    const glm::vec3 scale(b.sx, b.sy, b.sz);
                    bone.scale = scale == glm::vec3(0.0f) ? glm::vec3(1.0f) : scale;
                }
                return SetActor(host, bones, ctx.plugin, q.actor,
                                out.empty() ? std::nullopt : std::optional(std::move(out)));
            });
        host.scope.Handle<Op::ActorBoneOverrideClear>(
            [this, &host](CallContext& ctx, const abi::ActorBoneOverrideClearRequest& q) {
                return SetActor<Bones>(host, bones, ctx.plugin, q.actor, std::nullopt);
            });
        // Both have no call to take them back: the values that change nothing do it.
        host.scope.Handle<Op::ActorTintSet>(
            [this, &host](CallContext& ctx, const abi::ActorTintSetRequest& q) {
                if (!Within(q.r, 0, 4) || !Within(q.g, 0, 4) || !Within(q.b, 0, 4) || !Within(q.a, 0, 1) ||
                    !Within(q.emissive, 0, 1))
                    return Status::BadArguments;
                const Tint tint{{q.r, q.g, q.b, q.a}, q.emissive};
                const bool plain = tint.colour == glm::vec4(1.0f) && tint.emissive == 0;
                return SetActor(host, tints, ctx.plugin, q.actor, plain ? std::nullopt : std::optional(tint));
            });
        host.scope.Handle<Op::ActorScaleSet>(
            [this, &host](CallContext& ctx, const abi::ActorScaleSetRequest& q) {
                if (!Within(q.sx, 0, 64) || !Within(q.sy, 0, 64) || !Within(q.sz, 0, 64))
                    return Status::BadArguments;
                const glm::vec3 scale(q.sx, q.sy, q.sz);
                return SetActor(host, scales, ctx.plugin, q.actor,
                                scale == glm::vec3(1.0f) ? std::nullopt : std::optional(scale));
            });
    }

    // The caller holds the mutex of ModRev2.
    void ModHost::PoseModActors() {
        if (!motionArea)
            return;
        std::lock_guard lock(motionArea->mutex);
        motionArea->bones.Each([&](const std::string&, uint64_t actor, const auto& bones) {
            auto& out = modRev2.frameBones[actor];
            out.insert(out.end(), bones.begin(), bones.end());
        });
    }

    // The caller holds the mutex of ModHooks.
    void ModHost::StyleModActors() {
        if (!motionArea || !modLive)
            return;
        auto& state = *motionArea;
        std::lock_guard lock(state.mutex);
        const auto style = [&](uint64_t key) -> entity::EntityRenderer::FrameIn::ModStyle& {
            const uint64_t actor = key ? key : modLive->Movement().RuntimeId();
            const auto [it, fresh] = modFrameStyles.try_emplace(actor);
            // The style of one actor goes before the one of its type, so it starts from that.
            if (fresh && !modFrameTypeStyles.empty()) {
                entity::Entity found;
                const std::string type = !key                                     ? "minecraft:player"
                                         : modLive->Entities().Find(actor, found) ? found.type
                                                                                  : std::string();
                if (const auto kind = modFrameTypeStyles.find(type); kind != modFrameTypeStyles.end())
                    it->second = kind->second;
            }
            return it->second;
        };
        std::set<uint64_t> actors;
        const auto note = [&](const std::string&, uint64_t actor, const auto&) {
            actors.insert(actor);
        };
        state.tints.Each(note);
        state.scales.Each(note);
        for (const uint64_t actor : actors) {
            auto& out = style(actor);
            if (const auto* tint = state.tints.Find(actor)) {
                for (int i = 0; i < 3; ++i)
                    out.tint[i] *= tint->colour[i];
                out.alpha *= tint->colour.a;
                out.emissive = std::max(out.emissive, tint->emissive);
            }
            if (const auto* scale = state.scales.Find(actor))
                out.scale *= *scale;
        }
    }

    void ModHost::ModMotionState::RegisterBus(ModHost& host) {
        host.scope.Handle<Op::PluginBusSubscribe>(
            [this](CallContext& ctx, const abi::PluginBusSubscribeRequest& q) {
                if (q.topic.empty() || q.topic.size() > kLongestTopic)
                    return Status::BadArguments;
                std::lock_guard lock(mutex);
                auto& mine = topics[ctx.plugin];
                if (q.enabled && mine.size() >= kMostTopics && !mine.contains(q.topic))
                    return Status::Failed;
                if (q.enabled)
                    mine.insert(q.topic);
                else
                    mine.erase(q.topic);
                if (mine.empty())
                    topics.erase(ctx.plugin);
                return Status::Ok;
            });
        host.scope.Handle<Op::PluginBusPublish>(
            [this, &host](CallContext& ctx, const abi::PluginBusPublishRequest& q) -> Result<uint32_t> {
                if (q.topic.empty() || q.topic.size() > kLongestTopic || q.payload.size() > kLargestMessage)
                    return std::unexpected(Status::BadArguments);
                std::set<std::string> hearers;
                {
                    std::lock_guard lock(mutex);
                    for (const auto& [plugin, heard] : topics)
                        if (heard.contains(q.topic))
                            hearers.insert(plugin);
                }
                if (hearers.empty())
                    return 0u;
                const std::string event(abi::SnakeName(abi::Event::PluginBusMessage));
                uint32_t delivered = 0;
                for (const mods::ModInfo& info : host.deps.manager.List())
                    if (info.state == "running" && hearers.contains(info.name) &&
                        std::ranges::contains(info.hooks, event))
                        ++delivered;
                if (delivered == 0)
                    return 0u;
                std::lock_guard lock(mutex);
                if (published.size() >= kMostPublished ||
                    publishedBytes + q.payload.size() > kMostPublishedBytes)
                    return std::unexpected(Status::Unavailable);
                publishedBytes += q.payload.size();
                published.push_back({ctx.plugin, q.topic, q.payload});
                return delivered;
            });
    }

    void ModHost::ModMotionState::Deliver(mods::ModManager& manager) {
        std::vector<abi::EventPluginBusMessage> messages;
        {
            // What plugins publish in answer comes with the next frame.
            std::lock_guard lock(mutex);
            messages.swap(published);
            publishedBytes = 0;
        }
        for (const auto& message : messages) {
            std::vector<std::string> hearers;
            {
                std::lock_guard lock(mutex);
                for (const auto& [plugin, heard] : topics)
                    if (heard.contains(message.topic))
                        hearers.push_back(plugin);
            }
            const abi::Writer w = abi::host::Encode<abi::Event::PluginBusMessage>(message);
            for (const std::string& plugin : hearers)
                manager.DispatchTo(plugin, abi::Event::PluginBusMessage, w);
        }
    }

    void ModHost::ModMotionState::ForgetWorld(audio::AudioEngine& engine) {
        std::lock_guard lock(mutex);
        paths.clear();
        shakes.clear();
        for (const auto& [key, e] : emitters)
            if (e.voice)
                engine.Stop(e.voice);
        emitters.clear();
        // Runtime ids belong to one connection.
        const auto own = [](uint64_t actor) {
            return actor == 0;
        };
        bones.KeepKeys(own);
        tints.KeepKeys(own);
        scales.KeepKeys(own);
    }

    void ModHost::SetupModMotion() {
        motionArea = std::make_shared<ModMotionState>();
        motionArea->RegisterCamera(*this);
        motionArea->RegisterAudio(*this);
        motionArea->RegisterActors(*this);
        motionArea->RegisterBus(*this);
    }

    void ModHost::PumpModMotion(GameSession* live) {
        auto& state = *motionArea;
        const uint64_t world = live ? live->World().Serial() : 0;
        if (live != state.session || world != state.world) {
            state.session = live;
            state.world = world;
            state.ForgetWorld(deps.audioEngine);
        }
        state.ShowDsp(deps.audioEngine);
        if (live)
            state.PlayEmitters(*this, *live);
        state.Deliver(deps.manager);
    }

    void ModHost::DropModMotion(const std::string& plugin) {
        if (!motionArea)
            return;
        auto& state = *motionArea;
        std::lock_guard lock(state.mutex);
        state.paths.erase(plugin);
        std::erase_if(state.shakes, [&](const ModMotionState::Shake& s) {
            return s.plugin == plugin;
        });
        state.dsp.Drop(plugin);
        state.dspChanged = true;
        std::erase_if(state.emitters, [&](const auto& e) {
            if (e.first.first != plugin)
                return false;
            if (e.second.voice)
                deps.audioEngine.Stop(e.second.voice);
            return true;
        });
        state.bones.Drop(plugin);
        state.tints.Drop(plugin);
        state.scales.Drop(plugin);
        state.topics.erase(plugin);
    }
}

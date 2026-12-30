#include "client/features/mods/ModSystemState.hpp"

#include <cmath>

namespace perlin::mods {
    namespace {
        using abi::Op;
        using abi::Status;

        constexpr float kQuietStart = 0.001f; // a silent sound would not start at all
        constexpr uint32_t kMaxFadeMs = 60000;
        constexpr auto kMusicPatience = std::chrono::seconds(30);

        std::vector<audio::Voice> MusicVoices(const audio::AudioEngine& engine) {
            std::vector<uint64_t> ids;
            std::vector<audio::Voice> music;
            if (!engine.TryActiveVoices(ids))
                return music;
            for (const uint64_t id : ids)
                if (auto voice = engine.InspectVoice(id); voice && voice->category == audio::Category::Music)
                    music.push_back(std::move(*voice));
            return music;
        }

        void FadeOut(ModHost& host, uint64_t voice, uint32_t fadeMs) {
            if (fadeMs)
                host.deps.audioEngine.FadeVolume(voice, static_cast<float>(fadeMs) / 1000.0f, 0.0f);
            else
                host.deps.audioEngine.Stop(voice);
            host.systemArea->fadingMusic[voice] =
                ModHost::Clock::now() + std::chrono::milliseconds(fadeMs + 50);
        }

        bool Ask(ModHost& host, audio::SoundSystem::Starting& sound) {
            auto& state = *host.systemArea;
            static uint64_t next = 0;
            abi::EventSoundStarting event{++next,
                                          sound.name,
                                          sound.position.x,
                                          sound.position.y,
                                          sound.position.z,
                                          sound.volume,
                                          sound.pitch,
                                          0,
                                          static_cast<abi::AudioCategory>(sound.category),
                                          sound.fromServer};
            {
                std::lock_guard lock(state.mutex);
                state.starting = &sound;
                state.startingId = event.id;
            }
            abi::Writer w;
            w.write(event);
            const bool cancelled = host.deps.manager.Dispatch(abi::Event::SoundStarting, w, 20.0);
            std::lock_guard lock(state.mutex);
            state.starting = nullptr;
            state.startingId = 0;
            return !cancelled;
        }
    }

    void SetupSystemSounds(ModHost& host) {
        host.scope.Register(Op::SoundStartingEdit, [&host](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::SoundStartingEditRequest>();
            if (!NoArguments(r) || !std::isfinite(q.volume) || q.volume < 0 || !std::isfinite(q.pitch) ||
                q.pitch <= 0)
                return Status::BadArguments;
            auto& state = *host.systemArea;
            std::lock_guard lock(state.mutex);
            if (!state.starting || q.id != state.startingId)
                return Status::Unavailable;
            if (!q.name.empty() && !host.deps.sounds.KnownAsMusic(q.name))
                return Status::NotFound;
            if (!q.name.empty())
                state.starting->name = q.name;
            state.starting->volume = std::min(q.volume, 10.0f);
            state.starting->pitch = std::min(q.pitch, 10.0f);
            return Status::Ok;
        });

        host.scope.Register(Op::MusicControl, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::MusicControlRequest>();
            if (!NoArguments(r) || q.fadeMs > kMaxFadeMs)
                return Status::BadArguments;
            if (!q.track.empty() && !host.deps.sounds.KnownAsMusic(q.track).value_or(false))
                return Status::NotFound;
            auto& state = *host.systemArea;
            {
                std::lock_guard lock(state.mutex);
                if (q.hold)
                    state.musicHolds.insert(ctx.plugin);
                else
                    state.musicHolds.erase(ctx.plugin);
                for (const auto& voice : MusicVoices(host.deps.audioEngine))
                    if (!state.fadingMusic.contains(voice.id))
                        FadeOut(host, voice.id, q.fadeMs);
                if (state.music && !state.music->voice)
                    host.deps.sounds.Stop(state.music->track);
                state.music.reset();
            }
            Status status = Status::Ok;
            // Without the lock: a new sound asks the plugins about itself.
            if (!q.track.empty()) {
                audio::PlaybackOptions playback;
                playback.late = true;
                const auto& camera = host.deps.camera;
                if (host.deps.sounds.PlayNamed(q.track, {camera.x, camera.y, camera.z},
                                               q.fadeMs ? kQuietStart : 1.0f, 1.0f, false, playback)) {
                    std::lock_guard lock(state.mutex);
                    state.music = {ctx.plugin, q.track, ModHost::Clock::now(), q.fadeMs, 0};
                } else {
                    status = Status::Failed;
                }
            }
            std::lock_guard lock(state.mutex);
            host.deps.sounds.HoldMusic(state.music || !state.musicHolds.empty());
            return status;
        });

        host.scope.Register(Op::MusicStateGet, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!NoArguments(r))
                return Status::BadArguments;
            auto& state = *host.systemArea;
            std::lock_guard lock(state.mutex);
            abi::MusicStateGetResponse out;
            uint64_t latest = 0;
            for (const auto& voice : MusicVoices(host.deps.audioEngine)) {
                if (state.fadingMusic.contains(voice.id) || voice.id < latest || !voice.pcm->rate)
                    continue;
                latest = voice.id;
                out = {true, voice.name, static_cast<uint64_t>(voice.cursor * 1000.0 / voice.pcm->rate),
                       static_cast<uint64_t>(voice.pcm->Frames()) * 1000 / voice.pcm->rate};
            }
            w.write(out);
            return Status::Ok;
        });
    }

    void PumpSystemSounds(ModHost& host) {
        auto& state = *host.systemArea;
        const bool wanted = host.deps.manager.Wants(abi::Event::SoundStarting);
        if (wanted != state.soundsWatched) {
            state.soundsWatched = wanted;
            if (wanted)
                host.deps.sounds.SetStartHook([&host](audio::SoundSystem::Starting& sound) {
                    return Ask(host, sound);
                });
            else
                host.deps.sounds.SetStartHook(nullptr);
        }
        std::lock_guard lock(state.mutex);
        const auto now = ModHost::Clock::now();
        std::erase_if(state.fadingMusic, [&](const auto& entry) {
            if (now < entry.second)
                return false;
            host.deps.audioEngine.Stop(entry.first);
            return true;
        });
        if (!state.music)
            return;
        auto& music = *state.music;
        if (music.voice) {
            if (!host.deps.audioEngine.Active(music.voice))
                state.music.reset();
        } else {
            for (const auto& voice : MusicVoices(host.deps.audioEngine))
                if (!state.fadingMusic.contains(voice.id)) {
                    music.voice = voice.id;
                    if (music.fadeMs)
                        host.deps.audioEngine.FadeVolume(voice.id, static_cast<float>(music.fadeMs) / 1000.0f,
                                                         voice.volume / kQuietStart);
                    break;
                }
            if (!music.voice && now - music.asked > kMusicPatience)
                state.music.reset();
        }
        if (!state.music)
            host.deps.sounds.HoldMusic(!state.musicHolds.empty());
    }

    void DropSystemSounds(ModHost& host, const std::string& plugin) {
        auto& state = *host.systemArea;
        std::lock_guard lock(state.mutex);
        if (state.music && state.music->plugin == plugin) {
            // The game's own sound with this name can only be the same music.
            if (state.music->voice)
                host.deps.audioEngine.Stop(state.music->voice);
            host.deps.sounds.Stop(state.music->track);
            state.music.reset();
        }
        state.musicHolds.erase(plugin);
        host.deps.sounds.HoldMusic(state.music || !state.musicHolds.empty());
    }
}

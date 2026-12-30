#include "client/systems/audio/MusicPlayer.hpp"
#include "client/systems/audio/AudioEngine.hpp"
#include "network/http/Http.hpp"
#include "network/java/JavaProtocol.hpp"
#include "util/FileIo.hpp"
#include "util/JsonValue.hpp"
#include "util/Log.hpp"
#include "util/Paths.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <random>
#include <vector>

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include <stb_vorbis.c>

namespace perlin::audio {
    namespace {
        namespace fs = std::filesystem;
        using namespace std::chrono_literals;
        struct Track {
            MusicScene scene;
            std::string hash;
            size_t size;
        };

        bool ParseCatalog(const std::string& bytes, std::vector<Track>& tracks) {
            json::Value index;
            std::string error;
            if (!json::Value::Parse(bytes, index, error))
                return false;
            const auto* objects = index.Find("objects");
            if (!objects)
                return false;
            constexpr std::string_view prefix = "minecraft/sounds/music/";
            for (const auto& [key, entry] : objects->ObjectOrEmpty()) {
                if (!key.starts_with(prefix))
                    continue;
                const auto scene = MusicFor(std::string_view(key).substr(prefix.size()));
                const auto* hash = entry.Find("hash");
                const auto* size = entry.Find("size");
                if (!hash || !size || scene == MusicScene::Off)
                    continue;
                const auto& h = hash->StringOrEmpty();
                const double n = size->NumberOr();
                if (h.size() == 40 && h.find_first_not_of("0123456789abcdef") == h.npos &&
                    n > 0 && n <= (32u << 20))
                    tracks.push_back({scene, h, static_cast<size_t>(n)});
            }
            return !tracks.empty();
        }

        std::string Metadata(const std::string& url) {
            if (!url.starts_with("https://piston-meta.mojang.com/") &&
                !url.starts_with("https://launchermeta.mojang.com/"))
                return {};
            auto result = http::GetUrlSystemFirst(url, {}, 10);
            return result.status == 200 ? std::move(result.body) : std::string{};
        }

        bool Catalog(const fs::path& root, std::vector<Track>& tracks, const std::atomic<bool>& quit) {
            const auto cache = root / "1.21.4.json";
            std::string bytes, error;
            if (file::Read(cache, bytes) && ParseCatalog(bytes, tracks))
                return true;
            json::Value manifest, version;
            bytes = Metadata("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json");
            if (!json::Value::Parse(bytes, manifest, error) || quit)
                return false;
            const auto* versions = manifest.Find("versions");
            if (!versions)
                return false;
            for (const auto& v : versions->ArrayOrEmpty()) {
                if (!v.Find("id") || v.Find("id")->StringOrEmpty() != "1.21.4" || !v.Find("url"))
                    continue;
                bytes = Metadata(v.Find("url")->StringOrEmpty());
                if (!json::Value::Parse(bytes, version, error) || quit)
                    return false;
                const auto* index = version.Find("assetIndex");
                if (!index || !index->Find("url"))
                    return false;
                bytes = Metadata(index->Find("url")->StringOrEmpty());
                if (!ParseCatalog(bytes, tracks))
                    return false;
                file::Write(cache, bytes);
                return true;
            }
            return false;
        }

        bool Valid(const Track& track, const std::string& bytes) {
            return bytes.size() == track.size && bytes.starts_with("OggS") &&
                   java::Sha1Hex({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}) == track.hash;
        }

        bool Load(const fs::path& root, const Track& track, std::string& bytes, bool online) {
            const auto path = root / (track.hash + ".ogg");
            std::error_code ec;
            if (fs::file_size(path, ec) == track.size && file::Read(path, bytes) && Valid(track, bytes))
                return true;
            if (!online)
                return false;
            const auto url = "https://resources.download.minecraft.net/" + track.hash.substr(0, 2) + "/" + track.hash;
            auto response = http::GetUrlSystemFirst(url, {}, 20);
            if (response.status != 200 || !Valid(track, response.body))
                return false;
            bytes = std::move(response.body);
            file::Write(path, bytes);
            return true;
        }

        // Only the compressed song and a short PCM buffer are resident.
        template<class Active>
        bool StreamTrack(AudioEngine& engine, const std::string& bytes, Active active) {
            std::unique_ptr<stb_vorbis, decltype(&stb_vorbis_close)> decoder(
                stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(bytes.data()),
                                       static_cast<int>(bytes.size()), nullptr, nullptr), stb_vorbis_close);
            if (!decoder)
                return false;
            const auto info = stb_vorbis_get_info(decoder.get());
            const auto id = engine.StreamOpen({static_cast<int>(info.sample_rate), info.channels,
                                               Category::Music, 0.0f});
            if (!id)
                return false;
            struct CloseStream {
                AudioEngine& engine;
                uint32_t id;
                ~CloseStream() { engine.StreamClose(id); }
            } close{engine, id};
            std::array<int16_t, 8192> samples{};
            StreamStatus status;
            float gain = 0;
            bool eof = false;
            while (active()) {
                int frames = 0;
                if (!eof && status.bufferedMs < 500) {
                    frames = stb_vorbis_get_samples_short_interleaved(decoder.get(), info.channels,
                                                                      samples.data(), int(samples.size()));
                    eof = frames == 0;
                }
                if (!engine.StreamWrite(id, samples.data(), frames * info.channels, status))
                    return false;
                if (eof && status.bufferedMs < 40)
                    return true;
                if (status.bufferedMs >= 500 || eof) {
                    if (gain < 1) {
                        gain = std::min(1.f, gain + 0.04f);
                        engine.StreamUpdate(id, gain, false, {}, 16);
                    }
                    std::this_thread::sleep_for(30ms);
                }
            }
            for (; gain > 0; gain -= 0.08f) {
                engine.StreamUpdate(id, gain, false, {}, 16);
                std::this_thread::sleep_for(25ms);
            }
            return true;
        }
    }

    void MusicPlayer::Update(AudioEngine& engine, MusicScene scene) {
        if (wanted.load() != scene)
            wanted = scene;
        if (scene != MusicScene::Off && !worker.joinable()) {
            quit = false;
            worker = std::thread([this, &engine] {
                try {
                    Run(engine);
                } catch (const std::exception& error) {
                    Log("music", "playback stopped: {}", error.what());
                }
            });
        }
    }

    void MusicPlayer::Stop() {
        quit = true;
        if (worker.joinable())
            worker.join();
    }

    void MusicPlayer::Run(AudioEngine& engine) {
        const auto root = fs::path(paths::DataDir()) / "music";
        std::error_code ec;
        fs::create_directories(root, ec);
        std::mt19937 rng(std::random_device{}());
        std::vector<Track> tracks;
        std::string last;
        while (!quit) {
            const auto scene = wanted.load();
            const auto active = [&] { return !quit && wanted == scene; };
            if (scene == MusicScene::Off) {
                std::this_thread::sleep_for(100ms);
                continue;
            }
            bool played = false;
            if (!tracks.empty() || Catalog(root, tracks, quit)) {
                std::shuffle(tracks.begin(), tracks.end(), rng);
                std::stable_partition(tracks.begin(), tracks.end(), [&](const Track& t) { return t.hash != last; });
                std::string bytes;
                bool online = true;
                for (const auto group : {scene, MusicScene::Game}) {
                    for (const auto& track : tracks) {
                        if (!active() || track.scene != group)
                            continue;
                        if (!Load(root, track, bytes, online)) {
                            online = false; // Try cached alternatives immediately when offline.
                            continue;
                        }
                        if (active()) {
                            Log("music", "streaming {}", track.hash);
                            played = StreamTrack(engine, bytes, active);
                            last = track.hash;
                        }
                        break;
                    }
                    if (played || group == MusicScene::Game || !active())
                        break;
                }
            }
            if (!played && active())
                Log("music", "no playable track available, retrying in 15 seconds");
            const int seconds = !played ? 15 : scene == MusicScene::Menu ? 5 : 25 + int(rng() % 36);
            for (int i = 0; active() && i < seconds * 10; ++i)
                std::this_thread::sleep_for(100ms);
        }
    }
}

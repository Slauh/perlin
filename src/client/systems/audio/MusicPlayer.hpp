#pragma once
#include <atomic>
#include <thread>
#include <string_view>

namespace perlin::audio {
    class AudioEngine;
    enum class MusicScene { Off, Menu, Game, Creative, Nether, End };

    constexpr MusicScene MusicFor(std::string_view path) {
        if (!path.ends_with(".ogg"))
            return MusicScene::Off;
        if (path.starts_with("menu/"))
            return MusicScene::Menu;
        if (path.starts_with("game/creative/"))
            return MusicScene::Creative;
        if (path.starts_with("game/nether/"))
            return MusicScene::Nether;
        if (path == "game/end/end.ogg")
            return MusicScene::End;
        if (path.starts_with("game/") && path.find('/', 5) == path.npos)
            return MusicScene::Game;
        return MusicScene::Off;
    }

    class MusicPlayer {
    public:
        ~MusicPlayer() { Stop(); }
        void Update(AudioEngine& engine, MusicScene scene);
        void Stop();

    private:
        void Run(AudioEngine& engine);
        std::atomic<MusicScene> wanted{MusicScene::Off};
        std::atomic<bool> quit{false};
        std::thread worker;
    };
}

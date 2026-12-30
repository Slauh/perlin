#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace perlin::platform {
    struct MediaReport {
        bool available = false, playing = false, hasCover = false;
        std::string player, title, artist, album;
        uint64_t positionMs = 0, durationMs = 0;
    };
    enum class MediaCommand { Play, Pause, Toggle, Next, Previous, Seek };

    // The bus that desktop programs talk over. Only services that already run are called, never started.
    class DesktopBus;

    // Media player, notifications and screen reader of the desktop. Everything slow runs on a thread
    // that starts with the first question. Elsewhere than on Linux nothing is available.
    class DesktopServices {
    public:
        DesktopServices();
        ~DesktopServices();
        DesktopServices(const DesktopServices&) = delete;
        DesktopServices& operator=(const DesktopServices&) = delete;

        // As last seen, at most about half a second old. The first question waits for an answer.
        MediaReport Media();
        // The encoded picture of the current track, empty without one. Only pictures on this computer.
        std::vector<uint8_t> Cover();
        // These wait shortly for the service and tell whether it took the request.
        bool Control(MediaCommand command, uint64_t positionMs);
        bool Notify(const std::string& title, const std::string& body);
        bool Say(const std::string& text, bool interrupt);

    private:
        using Clock = std::chrono::steady_clock;
        bool Ask(std::function<bool()> request);
        void Start();
        void Work();
        void ReadMedia();

        std::mutex mutex;
        std::condition_variable wake, answered;
        std::deque<std::function<void()>> requests;
        MediaReport media;
        std::string coverPath;
        Clock::time_point mediaAt{}, mediaUntil{};
        uint64_t mediaRound = 0;
        // Of the thread.
        std::unique_ptr<DesktopBus> bus;
        std::string service, trackId;
        std::thread thread;
        bool stopping = false;
    };

    // "file:///a%20b" as "/a b", empty for anything that is not a file here.
    std::string LocalFileOf(const std::string& url);
    // Lines for the speech service, with a leading dot doubled.
    std::string SpeechBlock(const std::string& text);
}

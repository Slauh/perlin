#pragma once
#include <mutex>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace perlin::platform {
    // A small window with the progress of a video export, as the window of the game shows nothing new
    // until the export is over. Phones, consoles and browsers have no second window.
    class ExportWindow {
    public:
        // Any thread. No text closes the window.
        void Show(const std::string& text, float fraction);
        bool TakeCancel();

        // The thread that owns the windows.
        void Update();
        bool Handle(const SDL_Event& event);
        void Close();

    private:
        void Draw(const std::string& shown, float part);

        std::mutex mutex;
        std::string text;
        float fraction = 0;
        bool dirty = false, cancelled = false;
        SDL_Window* window = nullptr;
        bool unavailable = false;
    };
}

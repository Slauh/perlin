#include "client/platform/sdl/ExportWindow.hpp"

#include "util/Log.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <utility>

namespace perlin::platform {
    namespace {
        constexpr int kWidth = 400, kHeight = 116;
        constexpr SDL_FRect kCancel{276, 78, 110, 26};
#if defined(PERLIN_UWP) || defined(PERLIN_MOBILE) || defined(__EMSCRIPTEN__)
        constexpr bool kSecondWindow = false;
#else
        constexpr bool kSecondWindow = true;
#endif
    }

    void ExportWindow::Show(const std::string& shown, float part) {
        std::lock_guard lock(mutex);
        if (shown.empty())
            cancelled = false;
        dirty = true;
        text = shown;
        fraction = part;
    }

    bool ExportWindow::TakeCancel() {
        std::lock_guard lock(mutex);
        return std::exchange(cancelled, false);
    }

    void ExportWindow::Close() {
        if (window)
            SDL_DestroyWindow(window);
        window = nullptr;
    }

    void ExportWindow::Update() {
        if (!kSecondWindow)
            return;
        std::string shown;
        float part = 0;
        {
            std::lock_guard lock(mutex);
            if (!std::exchange(dirty, false))
                return;
            shown = text;
            part = fraction;
        }
        if (shown.empty()) {
            Close();
            unavailable = false;
            return;
        }
        if (!window && !unavailable) {
            // The game keeps the focus: without it, it would draw and export more slowly.
            window =
                SDL_CreateWindow("Perlin", kWidth, kHeight,
                                 SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_UTILITY | SDL_WINDOW_NOT_FOCUSABLE);
            unavailable = !window;
            if (unavailable)
                Log("sdl", "no window for the export progress: {}", SDL_GetError());
        }
        if (window)
            Draw(shown, part);
    }

    void ExportWindow::Draw(const std::string& shown, float part) {
        SDL_Surface* surface = SDL_GetWindowSurface(window);
        SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
        if (!renderer)
            return;
        const auto color = [&](uint32_t rgb) {
            SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(rgb >> 16), static_cast<Uint8>(rgb >> 8),
                                   static_cast<Uint8>(rgb), 255);
        };
        const auto fill = [&](const SDL_FRect& rect, uint32_t rgb) {
            color(rgb);
            SDL_RenderFillRect(renderer, &rect);
        };
        const float density = static_cast<float>(surface->w) / kWidth;
        SDL_SetRenderScale(renderer, density, density);
        color(0x1f2024);
        SDL_RenderClear(renderer);
        color(0xffffff);
        SDL_RenderDebugText(renderer, 14, 16, shown.c_str());
        constexpr float barWidth = kWidth - 28;
        fill({14, 38, barWidth, 14}, 0x0a0a0c);
        fill({15, 39, barWidth - 2, 12}, 0x3c3e45);
        fill({15, 39, (barWidth - 2) * std::clamp(part, 0.0f, 1.0f), 12}, 0x80c65a);
        fill(kCancel, 0x0a0a0c);
        fill({kCancel.x + 1, kCancel.y + 1, kCancel.w - 2, kCancel.h - 2}, 0x48494a);
        color(0xffffff);
        SDL_RenderDebugText(renderer, kCancel.x + 31, kCancel.y + 9, "Cancel");
        SDL_RenderPresent(renderer);
        SDL_DestroyRenderer(renderer);
        SDL_UpdateWindowSurface(window);
    }

    bool ExportWindow::Handle(const SDL_Event& event) {
        if (!window || SDL_GetWindowFromEvent(&event) != window)
            return false;
        const SDL_FPoint at{event.button.x, event.button.y};
        const bool cancel = event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
                            (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) ||
                            (event.type == SDL_EVENT_MOUSE_BUTTON_UP && SDL_PointInRectFloat(&at, &kCancel));
        std::lock_guard lock(mutex);
        cancelled = cancelled || cancel;
        dirty = dirty || event.type == SDL_EVENT_WINDOW_EXPOSED;
        return true;
    }
}

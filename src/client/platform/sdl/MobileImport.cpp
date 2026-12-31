#include "client/platform/sdl/MobileImport.hpp"
#include "util/Strings.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <memory>
#include <utility>

namespace perlin::platform {
    namespace {
        using ImportBuffer = std::array<char, 64 * 1024>;

        bool ValidMediaExtension(std::string_view extension) {
            constexpr size_t maxSuffixLength = 8; // Includes the leading dot.
            return extension.size() >= 2 && extension.size() <= maxSuffixLength && extension.front() == '.' &&
                   extension.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789", 1) ==
                       std::string_view::npos;
        }

        // Packs and shaders are listed by the name of their file.
        std::string SafeStem(std::string_view stem) {
            constexpr size_t longest = 80;
            std::string safe;
            for (const char c : stem) {
                const auto byte = static_cast<unsigned char>(c);
                const bool plain =
                    byte >= 0x80 || std::isalnum(byte) || std::string_view(" ._-+&()[]!'").contains(c);
                safe += plain ? c : '_';
            }
            if (safe.size() > longest) {
                size_t end = longest;
                while (end > 0 && (static_cast<unsigned char>(safe[end]) & 0xC0) == 0x80)
                    --end;
                safe.resize(end);
            }
            safe.erase(0, std::min(safe.find_first_not_of(". "), safe.size()));
            safe.erase(safe.find_last_not_of(". ") + 1);
            return safe;
        }

        bool IsPicture(std::string_view extension) {
            return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp";
        }

        std::string_view ImportExtension(std::string_view supplied, std::string_view bytes) {
            if (supplied == ".perlinmod" || supplied == ".perlinreplay" || supplied == ".mcpack" ||
                supplied == ".zip" || supplied == ".png" || supplied == ".wasm")
                return supplied;

            // Opaque provider names require a four-byte probe even for the short ZIP marker.
            if (bytes.size() < 4)
                return {};
            if (bytes.starts_with("PK"))
                return ".zip";
            if (bytes.starts_with(std::string_view("\0asm", 4)))
                return ".wasm";
            if (bytes.starts_with("\x89PNG"))
                return ".png";
            return {};
        }

        bool CopyImport(SDL_IOStream* input, FILE* output, ImportBuffer& buffer, size_t count) {
            while (count) {
                if (std::fwrite(buffer.data(), 1, count, output) != count)
                    return false;
                const auto status = SDL_GetIOStatus(input);
                if (status != SDL_IO_STATUS_READY)
                    return status == SDL_IO_STATUS_EOF;
                count = SDL_ReadIO(input, buffer.data(), buffer.size());
            }
            return SDL_GetIOStatus(input) == SDL_IO_STATUS_EOF;
        }
    }

    std::filesystem::path StageMobileImport(const std::filesystem::path& directory, const char* source,
                                            std::string_view kind, std::string_view name) {
        namespace fs = std::filesystem;
        std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> input(SDL_IOFromFile(source, "rb"),
                                                                    SDL_CloseIO);
        if (!input)
            return {};

        // Content providers can return non-seekable streams. Keep memory bounded
        // even for videos and large packs on 32-bit phones.
        ImportBuffer buffer;
        const size_t count = SDL_ReadIO(input.get(), buffer.data(), buffer.size());
        if (!count)
            return {};
        const size_t dot = name.rfind('.');
        std::string extension =
            dot == std::string_view::npos ? std::string() : str::Lower(std::string(name.substr(dot)));
        if (kind == "replay_media") {
            if (!ValidMediaExtension(extension))
                return {};
        } else if (kind != "screenshot" || !IsPicture(extension)) {
            const std::string_view bytes(buffer.data(), count);
            const auto detected = kind == "screenshot" && bytes.starts_with("\xFF\xD8\xFF")
                                      ? std::string_view(".jpg")
                                      : ImportExtension(extension, bytes);
            if (detected.empty())
                return {};
            if (detected != extension)
                extension = detected;
        }

        const auto prefix = ImportPrefix(kind);
        const auto stamp = std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
        const bool named = kind != "skin" && kind != "cape" && kind != "replay_media";
        const std::string stem = named ? SafeStem(name.substr(0, dot)) : std::string();
        const std::string file = stem.empty() ? prefix + std::to_string(stamp) : stem;
        auto path = directory / (file + extension);
        // An earlier import of that name can still be in use.
        std::error_code ec;
        for (int i = 2; i < 100 && fs::exists(path, ec); ++i)
            path = directory / (file + " " + std::to_string(i) + extension);
        FILE* out = std::fopen(path.string().c_str(), "wbx");
        if (!out)
            return {};
        const bool complete = CopyImport(input.get(), out, buffer, count);
        if (std::fclose(out) != 0 || !complete) {
            fs::remove(path, ec);
            return {};
        }
        return path;
    }
}

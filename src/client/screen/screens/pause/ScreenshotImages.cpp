#include "ScreenshotGallery.hpp"
#include "util/PackPath.hpp"
#include <stb_image_write.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>

namespace perlin::screen::screenshots {
    namespace {
        // Older Perlin captures are 32-bit top-down BI_RGB. Some stb versions
        // reject the signed height before converting it to a positive row count.
        bool LoadLegacyShot(const std::string& path, Texture& image) {
            std::ifstream in(paths::PackPath(path), std::ios::binary);
            unsigned char header[54];
            if (!in.read(reinterpret_cast<char*>(header), sizeof(header)))
                return false;
            const auto word = [&](int i) {
                return uint32_t(header[i]) | (uint32_t(header[i + 1]) << 8) |
                       (uint32_t(header[i + 2]) << 16) | (uint32_t(header[i + 3]) << 24);
            };
            if (header[0] != 'B' || header[1] != 'M' || word(10) != 54 || word(14) != 40 ||
                word(26) != 0x00200001u || word(30) != 0 || !(word(22) & 0x80000000u))
                return false;
            const uint32_t width = word(18), height = 0u - word(22);
            const uint64_t pixels = uint64_t(width) * height;
            if (!pixels || pixels > 40000000 || word(34) != pixels * 4 || word(2) != 54 + pixels * 4)
                return false;
            in.seekg(0, std::ios::end);
            if (in.tellg() != std::streamoff(word(2)))
                return false;
            in.seekg(54);
            std::vector<unsigned char> data(size_t(pixels) * 4);
            if (!in.read(reinterpret_cast<char*>(data.data()), data.size()))
                return false;
            for (size_t i = 0; i < data.size(); i += 4) {
                std::swap(data[i], data[i + 2]);
                data[i + 3] = 255;
            }
            image = {static_cast<int>(width), static_cast<int>(height), std::move(data)};
            return true;
        }

        bool LoadShot(const std::string& path, Texture& image) {
            int w = 0, h = 0;
            if (!ProbeTextureSize(path, w, h))
                return LoadLegacyShot(path, image);
            return w > 0 && h > 0 && int64_t(w) * h <= 40000000 && LoadTexture(path, image);
        }

        Picture Decode(int index, const std::string& path, bool full) {
            Picture result;
            result.index = index;
            result.full = full;
            Texture src;
            if (!LoadShot(path, src))
                return result;
            result.width = src.width;
            result.height = src.height;
            const int limit = full ? 4096 : 320;
            const int side = std::max(src.width, src.height);
            if (side <= limit) {
                result.pixels = std::move(src);
                return result;
            }
            auto& out = result.pixels;
            out.width = std::max(1, int(int64_t(src.width) * limit / side));
            out.height = std::max(1, int(int64_t(src.height) * limit / side));
            out.pixels.resize(size_t(out.width) * out.height * 4);
            for (int y = 0; y < out.height; ++y) {
                const size_t sy = size_t(y) * src.height / out.height;
                for (int x = 0; x < out.width; ++x) {
                    const size_t sx = size_t(x) * src.width / out.width;
                    std::memcpy(&out.pixels[(size_t(y) * out.width + x) * 4],
                                &src.pixels[(sy * src.width + sx) * 4], 4);
                }
            }
            return result;
        }

        template <class F> auto Schedule(const Run& run, F work) {
            using Result = std::invoke_result_t<F>;
            auto task = std::make_shared<std::packaged_task<Result()>>(std::move(work));
            auto result = task->get_future();
            if (!run || !run([task] {
                    (*task)();
                }))
                (*task)();
            return result;
        }
    }

    void Gallery::Clear() {
        *this = Gallery{};
    }

    void Gallery::Poll(const Run& run) {
        using namespace std::chrono_literals;
        if (exporting.valid() && exporting.wait_for(0s) == std::future_status::ready) {
            auto png = exporting.get();
            if (!png.empty())
                saved = platform::DownloadScreenshot(exportName, std::move(png));
            else
                message = "Could not export image";
        }
        if (saved && saved->load() != platform::SkinSave::Pending) {
            const auto state = saved->load();
            message = state == platform::SkinSave::Failed      ? "Save failed"
                      : state == platform::SkinSave::Cancelled ? ""
                                                               : "Image exported";
            saved.reset();
        }
        const bool full = preview >= 0;
        std::erase_if(ready, [&](const auto& pair) {
            return !visible.contains(pair.first) || pair.second.full != full;
        });
        if (loading.valid()) {
            if (loading.wait_for(0s) != std::future_status::ready)
                return;
            auto pic = loading.get();
            if (pic.full == full && visible.contains(pic.index))
                ready.emplace(pic.index, std::move(pic));
        }
        // One in-flight decode. A worker only owns the path, never a screen or renderer pointer.
        for (int index : visible) {
            if (ready.contains(index))
                continue;
            const auto path = paths::PackName(directory / paths::PackPath(shots[index].name));
            loading = Schedule(run, [index, path, full] {
                return Decode(index, path, full);
            });
            break;
        }
    }

    void Gallery::Export(const Run& run) {
        if (exporting.valid() || saved || preview < 0)
            return;
        auto name = paths::PackPath(shots[filtered[preview]].name);
        const auto path = paths::PackName(directory / name);
        exportName = paths::PackName(name.replace_extension(".png"));
        message = "Exporting...";
        exporting = Schedule(run, [path] {
            Texture image;
            std::string png;
            if (LoadShot(path, image)) {
                const auto append = [](void* dst, void* data, int bytes) {
                    static_cast<std::string*>(dst)->append(static_cast<const char*>(data), bytes);
                };
                if (!stbi_write_png_to_func(append, &png, image.width, image.height, 4, image.pixels.data(),
                                            image.width * 4))
                    png.clear();
            }
            return png;
        });
    }
}

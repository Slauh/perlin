#include "client/systems/multiplayer/java/shared/JavaSkins.hpp"
#include "client/systems/resources/TextureLoader.hpp"
#include "client/systems/resources/SkinLoader.hpp"
#include "network/http/Http.hpp"
#include <list>
#include <algorithm>
#include <mutex>
#include <unordered_map>
namespace perlin::java {
    namespace {
        bool ProviderCape(const std::string& key, Texture& image,
                          std::shared_ptr<const std::vector<uint8_t>>& frames) {
            if (key.empty())
                return false;
            std::string url;
            const auto id = key.substr(key.find(':') + 1);
            if (key.starts_with("optifine:"))
                url = "https://s.optifine.net/capes/" + id + ".png";
            else if (key.starts_with("labymod:"))
                url = "https://dl.labymod.net/capes/" + id;
            else if (key.starts_with("minecraftcapes:"))
                url = "https://api.minecraftcapes.net/profile/" + id;
            else
                return false;
            auto response = http::GetUrlSystemFirst(url, {}, 5);
            if (response.status != 200 || response.body.size() > 3 * 1024 * 1024)
                return false;
            std::string bytes = std::move(response.body);
            if (key.starts_with("minecraftcapes:")) {
                json::Value profile;
                std::string error;
                if (!json::Value::Parse(bytes, profile, error))
                    return false;
                const auto* textures = profile.Find("textures");
                const auto* cape = textures ? textures->Find("cape") : nullptr;
                bool found = false;
                for (const auto field : {"animated_cape_url", "cape_url"}) {
                    const auto* value = profile.Find(field);
                    if (!value)
                        continue;
                    const auto& link = value->StringOrEmpty();
                    const auto slash = link.find('/', 8);
                    if (!link.starts_with("https://") || slash == link.npos || link.size() > 2048 ||
                        link.find_first_of("\r\n\\") != link.npos)
                        continue;
                    const auto host = link.substr(8, slash - 8);
                    if (host != "minecraftcapes.net" && !host.ends_with(".minecraftcapes.net"))
                        continue;
                    auto asset = http::GetUrlSystemFirst(link, {}, 5);
                    if (asset.status == 200 && asset.body.starts_with("\x89PNG")) {
                        bytes = std::move(asset.body);
                        found = true;
                        break;
                    }
                }
                if (!found && (!cape || !DecodeTextureBase64(cape->StringOrEmpty(), bytes, 3 * 1024 * 1024)))
                    return false;
            }
            // Some services supply only the used 22x17 atlas area. Pad to the next 2:1 canvas.
            if (bytes.size() < 33 || bytes.size() > 2 * 1024 * 1024 ||
                !bytes.starts_with("\x89PNG\r\n\x1a\n") || bytes.compare(12, 4, "IHDR") != 0)
                return false;
            const auto* png = reinterpret_cast<const unsigned char*>(bytes.data());
            if (png[16] || png[17] || png[20] || png[21])
                return false;
            const int w = png[18] * 256 + png[19], h = png[22] * 256 + png[23];
            Texture raw;
            if (w < 22 || h < 17 || w > 1024 || h > 2048 || !LoadTextureMemory(png, bytes.size(), raw) ||
                raw.width != w || raw.height != h)
                return false;
            if (w >= 64 && (w & (w - 1)) == 0 && h >= w && h % (w / 2) == 0) {
                image.width = w;
                image.height = w / 2;
                image.pixels.assign(raw.pixels.begin(), raw.pixels.begin() + w * image.height * 4);
                frames = std::make_shared<const std::vector<uint8_t>>(std::move(raw.pixels));
                return true;
            }
            int width = 64;
            while (width < w || (width / 2 < h && w != width))
                width *= 2;
            if (width > 1024)
                return false;
            image.width = width;
            image.height = width / 2;
            image.pixels.assign(width * width * 2, 0);
            for (int y = 0; y < std::min(h, image.height); ++y)
                std::copy_n(raw.pixels.data() + y * w * 4, w * 4, image.pixels.data() + y * width * 4);
            return true;
        }
    }

    std::shared_ptr<const entity::SkinData>
    DownloadTextures(const Textures& textures,
                     std::promise<std::shared_ptr<const entity::SkinData>> skinReady) {
        auto data = std::make_shared<entity::SkinData>();
        data->skinId = "java:" + textures.skin;
        data->slim = textures.slim;
        auto load = [](const std::string& path, bool cape, Texture& image) {
            if (path.empty() || TexturePath("https://textures.minecraft.net" + path) != path)
                return false;
            struct Entry {
                std::string key;
                Texture texture;
            };
            static std::mutex mutex;
            static std::list<Entry> lru;
            static std::unordered_map<std::string, std::list<Entry>::iterator> cache;
            const std::string key = (cape ? "cape:" : "skin:") + path;
            {
                std::lock_guard lock(mutex);
                if (auto it = cache.find(key); it != cache.end()) {
                    lru.splice(lru.begin(), lru, it->second);
                    image = it->second->texture;
                    return true;
                }
            }
            const auto response =
                http::Request("textures.minecraft.net", 443, true, "GET", path, {}, {}, {}, 8);
            if (response.status != 200 || !ValidTexturePng(response.body, cape) ||
                !LoadTextureMemory(reinterpret_cast<const unsigned char*>(response.body.data()),
                                   response.body.size(), image))
                return false;
            {
                std::lock_guard lock(mutex);
                if (!cache.contains(key)) {
                    lru.push_front({key, image});
                    cache.emplace(key, lru.begin());
                    while (lru.size() > 256) {
                        cache.erase(lru.back().key);
                        lru.pop_back();
                    }
                }
            }
            return true;
        };
        Texture skin, cape;
        if (load(textures.skin, false, skin)) {
            if (skin.height == 32) {
                if (!UpgradeLegacySkinTexture(skin)) {
                    skinReady.set_value({});
                    return {};
                }
                data->legacyUpgraded = true;
                data->slim = false;
                bool opaqueHat = true;
                for (int y = 0; y < 16; y++)
                    for (int x = 32; x < 64; x++)
                        if (skin.pixels[(y * 64 + x) * 4 + 3] < 128)
                            opaqueHat = false;
                if (opaqueHat)
                    for (int y = 0; y < 16; y++)
                        for (int x = 32; x < 64; x++)
                            skin.pixels[(y * 64 + x) * 4 + 3] = 0;
            }
            // The base head and body must be opaque, while the outer layer remains transparent.
            const auto opaque = [&](int x0, int y0, int x1, int y1) {
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++)
                        skin.pixels[(y * 64 + x) * 4 + 3] = 255;
            };
            opaque(0, 0, 32, 16);
            opaque(0, 16, 64, 32);
            opaque(16, 48, 48, 64);
            data->skinWidth = skin.width;
            data->skinHeight = skin.height;
            data->skinRgba = std::move(skin.pixels);
        }
        // A published skin is immutable. Adding a cape gets a new appearance
        // serial so the renderer rebuilds the layers for it.
        const bool hasPreview = (!textures.capeOverride.empty() || !textures.cape.empty()) && !data->skinRgba.empty();
        skinReady.set_value(hasPreview ? data : nullptr);
        std::shared_ptr<const std::vector<uint8_t>> frames;
        const bool provider = ProviderCape(textures.capeOverride, cape, frames);
        if (provider || load(textures.cape, true, cape)) {
            if (hasPreview) {
                data = std::make_shared<entity::SkinData>(*data);
                data->serial = entity::NextSkinSerial();
            }
            data->providerCape = provider;
            data->capeFrames = std::move(frames);
            data->capeWidth = cape.width;
            data->capeHeight = cape.height;
            data->capeRgba = std::move(cape.pixels);
        }
        if (data->skinRgba.empty() && data->capeRgba.empty())
            return {};
        return data;
    }
}

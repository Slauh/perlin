#pragma once
#include "client/systems/actor/EntityTracker.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

// Rules of the actor overrides that need no running client.
namespace perlin::mods {
    // Zero ticks keep an override until it is cleared or the plugin stops. Empty for a bad number.
    inline std::optional<std::chrono::steady_clock::time_point>
    LeaseEnd(std::chrono::steady_clock::time_point now, int32_t ticks) {
        if (ticks < 0)
            return std::nullopt;
        if (ticks == 0)
            return std::chrono::steady_clock::time_point::max();
        return now + std::chrono::milliseconds(50) * int64_t{ticks};
    }

    template <class... Numbers> bool Finite(Numbers... numbers) {
        return (std::isfinite(numbers) && ...);
    }

    inline std::string FullName(const std::string& name) {
        return name.empty() || name.contains(':') ? name : "minecraft:" + name;
    }

    // Plugins write alpha, red, green, blue from the highest byte down, the renderer reads it the other way.
    inline uint32_t RendererColour(uint32_t argb) {
        return (argb & 0xFF00FF00u) | ((argb >> 16) & 0xFFu) | ((argb & 0xFFu) << 16);
    }

    // The way a text or an item is turned: right, up and front. The front follows yaw and pitch of a player.
    inline glm::mat3 Facing(float yaw, float pitch, float roll = 0.0f) {
        const float y = glm::radians(yaw), p = glm::radians(pitch), r = glm::radians(roll);
        const glm::vec3 front(-std::sin(y) * std::cos(p), -std::sin(p), std::cos(y) * std::cos(p));
        const glm::vec3 right(std::cos(y), 0.0f, std::sin(y));
        const glm::vec3 up = glm::cross(front, right);
        return {right * std::cos(r) + up * std::sin(r), up * std::cos(r) - right * std::sin(r), front};
    }

    // Tags such as #swords or #minecraft:is_sword name the last word of an item.
    inline bool NamedByTag(std::string_view item, std::string_view tag) {
        const auto bare = [](std::string_view name) {
            return name.substr(name.find(':') + 1);
        };
        if (tag.starts_with('#'))
            tag.remove_prefix(1);
        item = bare(item);
        tag = bare(tag);
        if (tag.starts_with("is_"))
            tag.remove_prefix(3);
        const auto ends = [item](std::string_view word) {
            return !word.empty() && item.ends_with(word) &&
                   (item.size() == word.size() || item[item.size() - word.size() - 1] == '_');
        };
        return ends(tag) || (tag.ends_with('s') && ends(tag.substr(0, tag.size() - 1)));
    }

    // What plugins set, by plugin and key. If two plugins set the same key, the last one counts.
    template <class Key, class Value> class OwnedValues {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;

        void Set(const std::string& plugin, const Key& key, Value value, TimePoint until) {
            owners[plugin][key] = {std::move(value), until, ++serial};
        }
        bool Erase(const std::string& plugin, const Key& key) {
            const auto owner = owners.find(plugin);
            if (owner == owners.end() || owner->second.erase(key) == 0)
                return false;
            if (owner->second.empty())
                owners.erase(owner);
            ++serial;
            return true;
        }
        void Drop(const std::string& plugin) {
            if (owners.erase(plugin))
                ++serial;
        }
        void Clear() {
            owners.clear();
            ++serial;
        }
        void Expire(TimePoint now) {
            std::erase_if(owners, [&](auto& owner) {
                if (std::erase_if(owner.second, [&](const auto& entry) {
                        return now >= entry.second.until;
                    }))
                    ++serial;
                return owner.second.empty();
            });
        }
        template <class Keep> void KeepKeys(Keep&& keep) {
            std::erase_if(owners, [&](auto& owner) {
                std::erase_if(owner.second, [&](const auto& entry) {
                    return !keep(entry.first);
                });
                return owner.second.empty();
            });
            ++serial;
        }
        bool Empty() const {
            return owners.empty();
        }
        size_t Count(const std::string& plugin) const {
            const auto owner = owners.find(plugin);
            return owner == owners.end() ? 0 : owner->second.size();
        }
        bool Has(const std::string& plugin, const Key& key) const {
            const auto owner = owners.find(plugin);
            return owner != owners.end() && owner->second.contains(key);
        }
        // Changes with every edit, so that a frame can keep what it made of the values.
        uint64_t Serial() const {
            return serial;
        }
        struct Found {
            const std::string& plugin;
            const Value& value;
        };
        std::optional<Found> FindEntry(const Key& key) const {
            const std::string* owner = nullptr;
            const Entry* best = nullptr;
            for (const auto& [plugin, entries] : owners)
                if (const auto it = entries.find(key);
                    it != entries.end() && (!best || it->second.serial > best->serial)) {
                    owner = &plugin;
                    best = &it->second;
                }
            return best ? std::optional<Found>({*owner, best->value}) : std::nullopt;
        }
        const Value* Find(const Key& key) const {
            const auto found = FindEntry(key);
            return found ? &found->value : nullptr;
        }
        template <class Visit> void Each(Visit&& visit) const {
            for (const auto& [plugin, entries] : owners)
                for (const auto& [key, entry] : entries)
                    visit(plugin, key, entry.value);
        }

    private:
        struct Entry {
            Value value;
            TimePoint until;
            uint64_t serial = 0;
        };
        std::map<std::string, std::map<Key, Entry>> owners;
        uint64_t serial = 0;
    };

    // The slots of ActorArmorSet and EquipmentChanged.
    enum EquipmentSlot : int {
        kHeadSlot,
        kChestSlot,
        kLegsSlot,
        kFeetSlot,
        kElytraSlot,
        kMainHandSlot,
        kOffHandSlot
    };
    inline constexpr uint32_t kAllEquipment = (1u << 7) - 1;

    inline void HideEquipment(entity::Entity& actor, uint32_t hidden) {
        const auto hides = [hidden](int slot) {
            return (hidden & (1u << slot)) != 0;
        };
        for (int slot = kHeadSlot; slot <= kFeetSlot; ++slot) {
            const bool elytra = actor.armor[slot] == "minecraft:elytra";
            if (!hides(elytra ? kElytraSlot : slot))
                continue;
            actor.armor[slot].clear();
            actor.armorEnchanted[slot] = false;
            actor.armorColor[slot] = -1;
            actor.armorTrim[slot] = {};
        }
        if (hides(kMainHandSlot)) {
            actor.mainHand.clear();
            actor.mainHandHeadTexture.clear();
            actor.mainHandCrossbow = {};
        }
        if (hides(kOffHandSlot)) {
            actor.offHand.clear();
            actor.offHandHeadTexture.clear();
            actor.offHandCrossbow = {};
        }
    }

    // How high a horse jumps, in blocks, from its jump strength.
    inline float JumpHeight(double strength) {
        double height = 0;
        for (double speed = std::clamp(strength, 0.0, 10.0); speed > 0; speed = (speed - 0.08) * 0.98)
            height += speed;
        return static_cast<float>(height);
    }

    // Where an actor stands so that all of it fits into a rectangle of the screen.
    struct DollPlace {
        float centerX = 0, feetY = 0, pixelsPerBlock = 0;
    };
    inline DollPlace PlaceDoll(float x, float y, float width, float height, float zoom, float actorWidth,
                               float actorHeight) {
        // Arms and what they hold reach beyond the hit box.
        const float wide = std::max(actorWidth, 0.25f) * 2.0f, high = std::max(actorHeight, 0.25f) * 1.15f;
        const float block = std::min(width / wide, height / high) * zoom;
        return {x + width * 0.5f, y + (height + actorHeight * block) * 0.5f, block};
    }

    struct Pixels {
        int width = 0, height = 0;
        std::vector<uint8_t> rgba;
    };

    // The front of the head in a skin of the usual layout, with or without the second layer.
    inline Pixels SkinFace(const std::vector<uint8_t>& skin, int width, int height, bool hat) {
        const int unit = width / 64;
        if (unit <= 0 || height < 16 * unit || skin.size() < size_t(width) * size_t(height) * 4)
            return {};
        const int side = 8 * unit;
        Pixels face{side, side, std::vector<uint8_t>(size_t(side) * size_t(side) * 4)};
        const auto from = [&](int x, int y) {
            return skin.data() + (size_t(y) * size_t(width) + size_t(x)) * 4;
        };
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                uint8_t* out = face.rgba.data() + (size_t(y) * size_t(side) + size_t(x)) * 4;
                std::copy_n(from(8 * unit + x, 8 * unit + y), 4, out);
                if (!hat)
                    continue;
                const uint8_t* over = from(40 * unit + x, 8 * unit + y);
                const int alpha = over[3];
                for (int c = 0; c < 3; ++c)
                    out[c] = static_cast<uint8_t>((over[c] * alpha + out[c] * (255 - alpha)) / 255);
                out[3] = std::max(out[3], over[3]);
            }
        return face;
    }

    // What an item stack shows of itself. Wear and count do not make it another item.
    inline std::string EquipmentKey(const std::string& name, int aux, bool enchanted,
                                    const std::string& customName = {}) {
        if (name.empty())
            return {};
        return name + ";" + std::to_string(aux) + (enchanted ? ";e;" : ";;") + customName;
    }

    // Who left and who joined between two player lists, names by uuid.
    struct ListChange {
        std::string uuid, name;
        bool joined = false;
        bool operator==(const ListChange&) const = default;
    };
    inline std::vector<ListChange> ListChanges(const std::map<std::string, std::string>& before,
                                               const std::map<std::string, std::string>& now) {
        std::vector<ListChange> out;
        for (const auto& [uuid, name] : before)
            if (!now.contains(uuid))
                out.push_back({uuid, name, false});
        for (const auto& [uuid, name] : now)
            if (!before.contains(uuid))
                out.push_back({uuid, name, true});
        return out;
    }

    // An effect counts as given again when it is stronger or weaker, or lasts longer than before.
    template <class Effect> bool EffectRenewed(const Effect& before, const Effect& now) {
        return before.amplifier != now.amplifier || now.ticks > before.ticks + 1;
    }
}

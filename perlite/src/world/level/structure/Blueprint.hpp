#pragma once
#include "world/level/block/Blocks.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace perlin::server::structure {
    struct Box {
        int x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0; // inclusive
        bool Intersects(const Box& o) const {
            return x0 <= o.x1 && x1 >= o.x0 && y0 <= o.y1 && y1 >= o.y0 && z0 <= o.z1 && z1 >= o.z0;
        }
        void Encapsulate(const Box& o);
    };

    // A piece of a structure drawn block by block. A state is a Bedrock block, with at most the one
    // property that gives its direction: "oak_planks", "chest[minecraft:cardinal_direction=east]".
    class Blueprint {
    public:
        Blueprint(std::string_view name, int sizeX, int sizeY, int sizeZ);

        void Set(int x, int y, int z, std::string_view state);
        void Fill(int x0, int y0, int z0, int x1, int y1, int z1, std::string_view state);
        // The walls, floor and ceiling of a box, and what is inside; empty keeps the inside.
        void Hollow(int x0, int y0, int z0, int x1, int y1, int z1, std::string_view wall,
                    std::string_view inside = "air");
        void Chest(int x, int y, int z, std::string_view facing, std::string_view lootTable);
        void Loot(int x, int y, int z, std::string_view table);
        void Mob(int x, int y, int z, std::string_view id);
        // A floor of this block goes under the piece where there is no ground.
        void Bridge(std::string_view state) {
            bridge = state;
        }
        const std::string& BridgeBlock() const {
            return bridge;
        }
        // A column of nether brick goes from here down to the ground.
        void Support(int x, int z);
        void AbandonVillage() {
            std::erase_if(mobs, [](auto& mob) { return mob.text == "minecraft:iron_golem"; });
            for (auto& mob : mobs)
                if (mob.text == "minecraft:villager_v2")
                    mob.text = "minecraft:zombie_villager_v2";
            for (auto& block : states)
                if (block.starts_with("torch[") || block.contains("_door[") || block.starts_with("lantern"))
                    block = "air";
        }
        void ShipWood(std::string_view light, std::string_view dark) {
            for (auto& state : states) {
                if (state.starts_with("wooden_door"))
                    state.replace(0, 6, "oak");
                if (state.starts_with("trapdoor"))
                    state.insert(0, "oak_");
                const size_t off = state.starts_with("stripped_") ? 9 : 0;
                const auto block = std::string_view(state).substr(off);
                if (block.starts_with("dark_oak_"))
                    state.replace(off, 8, dark);
                else if (block.starts_with("oak_"))
                    state.replace(off, 3, light);
                if (state.starts_with("oak_door"))
                    state.replace(0, 3, "wooden");
                if (state.starts_with("oak_trapdoor"))
                    state.erase(0, 4);
            }
        }

        struct Extra {
            int x, y, z;
            std::string text;
        };
        struct Bed {
            int x, y, z;
            uint8_t color;
        };
        void MarkBed(int x, int y, int z, uint8_t color) {
            if (Contains(x, y, z))
                beds.push_back({x, y, z, color});
        }
        const std::vector<Bed>& Beds() const {
            return beds;
        }
        // 0 where nothing is drawn, else one above the index of a state.
        uint8_t At(int x, int y, int z) const {
            return cells[Index(x, y, z)];
        }
        // The blocks of the states once turned clockwise by quarters, after a reflection along z.
        std::vector<uint16_t> Blocks(int turns, bool mirrorZ) const;
        // Chests from the lowest up, x before z.
        std::vector<Extra> Chests() const;
        const std::vector<Extra>& Mobs() const {
            return mobs;
        }
        const std::vector<std::pair<int, int>>& Supports() const {
            return supports;
        }

        const std::string name;
        const int sizeX, sizeY, sizeZ;

    private:
        bool Contains(int x, int y, int z) const {
            return x >= 0 && y >= 0 && z >= 0 && x < sizeX && y < sizeY && z < sizeZ;
        }
        size_t Index(int x, int y, int z) const {
            return static_cast<size_t>((y * sizeX + x) * sizeZ + z);
        }
        std::vector<uint8_t> cells;
        std::vector<std::string> states;
        std::vector<Extra> chests, mobs;
        std::vector<Bed> beds;
        std::vector<std::pair<int, int>> supports;
        std::string bridge;
    };

    // Turns a position clockwise by quarters around the origin.
    std::pair<int, int> Turned(int turns, int x, int z);
}

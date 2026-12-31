#pragma once
#include "world/level/levelgen/bedrock/Random.hpp"
#include "world/level/levelgen/feature/BlockEditor.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

namespace perlin::server::bedrock {
    class BlockKinds;

    // `max` itself is never drawn.
    struct Range {
        int min = 0, max = 0;
    };

    struct Wood {
        Wood(std::string_view log, std::string_view leaves);
        BlockId Along(Direction way) const {
            return way == Direction::West || way == Direction::East ? alongX : alongZ;
        }
        BlockId upright, alongX, alongZ, leaves;
    };

    // What a tree takes the place of besides air and leaves.
    enum class Cover : uint8_t { Nothing, Ground, Water, PaleGarden, Mangrove, Poplar };

    inline constexpr std::array kTurns{Direction::South, Direction::West, Direction::North, Direction::East};
    inline constexpr std::array kVineSides{Direction::West, Direction::East, Direction::North,
                                           Direction::South};

    // The place where one tree grows, and what its wood and leaves may replace there.
    class TreeSite {
    public:
        // `soil` is a block that carries the tree besides dirt, or air.
        TreeSite(BlockEditor& world, MersenneTwister& random, const Wood& wood, Cover cover = Cover::Ground,
                 BlockId soil = kAirId);

        int Draw(Range range) const {
            return range.max - range.min > 1 ? range.min + random.NextInt(range.max - range.min) : range.min;
        }
        int DrawInclusive(Range range) const {
            return Draw({range.min, range.max + 1});
        }
        int DrawHeight(int shortest, int first, int second) const {
            shortest += random.NextInt(first);
            return shortest + random.NextInt(second);
        }
        // No word is drawn for a sure thing.
        bool Percent(float chance) const {
            return chance >= 100.0f || (chance > 0.0f && chance > random.NextFloat() * 100.0f);
        }

        bool Air(const IVec3& p) const;
        bool Water(const IVec3& p) const;
        bool Solid(const IVec3& p) const;
        // Air, water and the plants that a player can build over.
        bool Open(const IVec3& p) const;
        bool HasLeaves(const IVec3& p) const;
        bool CarriesTree(const IVec3& ground) const;
        bool Takes(const IVec3& p) const;
        // Trees may stand against a slope.
        bool PassesThrough(const IVec3& p) const;
        bool HasRoom(const IVec3& p, int height) const;

        bool PutLog(const IVec3& p, BlockId log) const;
        bool PutLeaves(const IVec3& p) const;
        // Leaves of the plain crowns, which also push vines and grass away.
        bool PushLeaves(const IVec3& p) const;
        void PutDirt(const IVec3& ground) const;
        void HangVine(const IVec3& from, Direction side, int length) const;
        void HangVines(const IVec3& log, float chance) const;

        BlockEditor& world;
        MersenneTwister& random;
        const Wood& wood;

    private:
        const BlockKinds* covers;
        BlockId soil;
    };

    // The sine of an angle in 65536ths of a turn.
    float Sine(float angle);

    // Leaves of a round layer around a trunk that is `width` blocks wide.
    bool PutRoundLayer(const TreeSite& site, const IVec3& p, int radius, int width);

    using Grown = std::optional<IVec3>;
    Grown GrowGiantConifer(const TreeSite& site, const IVec3& p, Range crown);
    Grown GrowGiantJungle(const TreeSite& site, const IVec3& p);
    Grown GrowAcacia(const TreeSite& site, const IVec3& p);
    // Dark oaks and pale oaks.
    Grown GrowBroadOak(const TreeSite& site, const IVec3& p, bool vines);
    Grown GrowCherry(const TreeSite& site, const IVec3& p);
    Grown GrowMangrove(const TreeSite& site, const IVec3& p, bool tall);
    Grown GrowPoplar(const TreeSite& site, const IVec3& p);
    void PutShelfMushroom(const TreeSite& site, const IVec3& log);
}

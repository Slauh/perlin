#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace perlin {
    class BlockRegistry;
}

namespace perlin::blockuse {
    // Spawn puts an entity on the block, such as an end crystal on obsidian. Bucket fills or empties one.
    enum class Use { Nothing, Interact, Place, Brush, Spawn, Bucket };

    bool IsReplaceable(std::string_view blockName);
    bool IsReplaceableCell(bool loaded, uint16_t blockId, const std::string& blockName);
    bool IsUpperSlabPlacement(int face, float clickY);

    bool IsUpsideDownStairPlacement(int face, float clickY, bool current);

    int StairDirection(float yaw);

    int PillarAxis(int face);
    bool IsInteractive(std::string_view blockName);
    inline constexpr int kMaxAnchorCharge = 4;
    // Whether the item adds a charge to the block.
    bool ChargesAnchor(std::string_view blockName, int anchorCharge, std::string_view heldName);
    // Whether the block answers the click itself, before the held item is placed or used. A respawn
    // anchor only does so to take glowstone or to spend a charge.
    bool TakesUse(const std::string& blockName, int anchorCharge, const std::string& heldName);
    // The same, from the block itself, with whether the item is one that places a block and where the
    // player looks.
    bool TakesUse(const BlockRegistry& registry, uint16_t block, const std::string& heldName, bool holdsBlock,
                  float yaw);

    // Whether the item puts an entity on blocks of some kind, and whether this block is one of them.
    bool SpawnsEntity(std::string_view heldName);
    bool SpawnsEntityOn(std::string_view heldName, std::string_view blockName);
    bool RidesOnRails(std::string_view heldName);

    struct Result {
        Use use = Use::Nothing;
        int dest[3] = {0, 0, 0};
    };

    Result Classify(const std::string& clickedName, bool clickedTakesUse, const std::string& neighbourName,
                    int clicked[3], int face, bool holdsItem, bool holdsBlock, bool sneaking,
                    bool brushing = false);
}

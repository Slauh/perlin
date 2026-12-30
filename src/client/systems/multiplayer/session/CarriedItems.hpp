#pragma once
#include "client/systems/multiplayer/session/InventoryActions.hpp"
#include "client/systems/multiplayer/session/Views.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace perlin::session {
    // The stack at a slot address, or null when the address is not part of the view.
    const ItemStackInfo* StackAt(const InventoryView& view, int address);

    struct CarriedItems {
        const ItemStackInfo& Held() const;
        bool ChestOpen() const;
        bool ContainerJustOpened() const;
        int WaterWalkSpeedEnchant(int depthStrider) const;
        int SoulSpeedEnchant() const;
        int SwiftSneakEnchant() const;

        void SelectSlot(int slot);
        bool TakeWorkbenchOpened();
        bool TakeChestOpened();

        struct Receipt {
            uint64_t sequence;
            int transaction, window;
            bool accepted;
            int status;
        };
        // Wire replies in order for this session. Polling does not consume another plugin's records.
        std::array<Receipt, 128> receipts{};
        uint64_t sequence = 0;
        void RecordReceipt(int transaction, int window, bool accepted, int status) {
            const auto next = ++sequence;
            receipts[(next - 1) % receipts.size()] = {next, transaction, window, accepted, status};
        }
        InventoryView inventory;
        CreativeCatalog creative;
        InventoryWindow window;
        bool useOffhand = false;
        bool attackOffhand = false;
        // A Bedrock server can let the off hand do what the main hand does.
        bool offhandParity = false;

        // Slots that plugins keep from the player's own clicks and keys.
        std::vector<int> lockedSlots;
        bool Locked(int address) const {
            return !lockedSlots.empty() && std::ranges::contains(lockedSlots, address);
        }

        // The container whose contents arrived last.
        struct Contents {
            uint64_t serial = 0; // grows with every arrival
            std::string type;
            std::optional<std::array<int, 3>> block;
        } contents;
    };
}

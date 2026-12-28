#pragma once
#include "client/systems/multiplayer/session/InventoryActions.hpp"
#include "client/systems/multiplayer/session/Views.hpp"

namespace perlin::session {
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
    };
}

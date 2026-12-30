#pragma once
#include "client/systems/multiplayer/InventorySlots.hpp"
#include "client/systems/multiplayer/session/CarriedItems.hpp"

#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

namespace perlin::session {
    // Stands in for the inventory actions of a session while plugins lock slots. What the player does with
    // a locked slot is not sent.
    class LockedInventory final : public InventoryActions {
    public:
        explicit LockedInventory(CarriedItems& carried) : carried(carried) {}
        InventoryActions& Over(InventoryActions& actions) {
            real = &actions;
            return *this;
        }

        bool Busy() const override {
            return real->Busy();
        }
        bool NeedsStandstill() const override {
            return real->NeedsStandstill();
        }
        void ClickSlot(int addr, bool right) override {
            if (Locked(addr))
                return;
            // The second click of a double click collects equal stacks, and would empty a locked slot.
            const auto now = std::chrono::steady_clock::now();
            const bool twice =
                !right && addr == lastClick && now - lastClickAt < std::chrono::milliseconds(300);
            lastClick = addr;
            lastClickAt = now;
            if (twice && LocksLike(carried.inventory.cursor))
                return;
            real->ClickSlot(addr, right);
        }
        void ShiftClick(int addr) override {
            if (!Locked(addr))
                real->ShiftClick(addr);
        }
        void AutoPlaceOne(int addr) override {
            if (!Locked(addr))
                real->AutoPlaceOne(addr);
        }
        bool SelectHotbarSlot(int slot) override {
            return real->SelectHotbarSlot(slot);
        }
        void HotbarKey(int addr, int hotbar) override {
            if (!Locked(addr) && !Locked(hotbar))
                real->HotbarKey(addr, hotbar);
        }
        void SwapOffhand(int addr) override {
            if (!Locked(addr) && !Locked(inventory::kOffhand))
                real->SwapOffhand(addr);
        }
        void SwapOffhand() override {
            if (!Locked(carried.inventory.selected) && !Locked(inventory::kOffhand))
                real->SwapOffhand();
        }
        void Spread(const std::vector<int>& slots, int mode) override {
            std::vector<int> open = slots;
            std::erase_if(open, [this](int slot) {
                return Locked(slot);
            });
            if (!open.empty())
                real->Spread(open, mode);
        }
        void FillRecipe(int index) override {
            // The server takes the ingredients from wherever they are.
            if (std::ranges::none_of(carried.lockedSlots, [](int slot) {
                    return slot < inventory::kInventoryCount;
                }))
                real->FillRecipe(index);
        }
        void CreativeClone(int addr) override {
            real->CreativeClone(addr);
        }
        void CreativePlace(int addr) override {
            if (!Locked(addr))
                real->CreativePlace(addr);
        }
        void CreativeTake(uint32_t entryId, int mode) override {
            real->CreativeTake(entryId, mode);
        }
        void DestroyCursor() override {
            real->DestroyCursor();
        }
        void DropCursor(bool whole) override {
            real->DropCursor(whole);
        }
        void DropSlot(int addr, bool whole) override {
            if (!Locked(addr))
                real->DropSlot(addr, whole);
        }
        bool SwapSlots(int a, int b) override {
            return !Locked(a) && !Locked(b) && real->SwapSlots(a, b);
        }
        FurnaceProgress Furnace() const override {
            return real->Furnace();
        }
        bool Open() override {
            return real->Open();
        }
        bool OpenMount() override {
            return real->OpenMount();
        }
        bool Close() override {
            return real->Close();
        }
        bool TakeServerClose() override {
            return real->TakeServerClose();
        }
        bool SendDropRequest(int slot, int count) override {
            return !Locked(slot) && real->SendDropRequest(slot, count);
        }
        void Pump() override {
            real->Pump();
        }

    private:
        bool Locked(int addr) const {
            return carried.Locked(addr);
        }
        bool LocksLike(const ItemStackInfo& item) const {
            return !item.Empty() && std::ranges::any_of(carried.lockedSlots, [&](int slot) {
                const auto* stack = StackAt(carried.inventory, slot);
                return stack && stack->name == item.name;
            });
        }

        CarriedItems& carried;
        InventoryActions* real = nullptr;
        int lastClick = -1;
        std::chrono::steady_clock::time_point lastClickAt{};
    };
}

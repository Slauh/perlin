#pragma once
#include "client/features/mods/ModSlots.hpp"
#include "client/systems/multiplayer/session/CarriedItems.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>

namespace perlin::mods {
    // Swaps of slots, done one after the other with the clicks and keys that a player would use.
    class SlotMoves {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;
        static constexpr size_t kMax = 512;
        static constexpr uint32_t kMaxPerTick = 16;

        bool Add(std::string plugin, int from, int to, uint32_t perTick) {
            if (queue.size() >= kMax)
                return false;
            queue.push_back({std::move(plugin), from, to, std::clamp(perTick, 1u, kMaxPerTick)});
            return true;
        }
        size_t Size() const {
            return queue.size();
        }
        void Clear() {
            queue.clear();
            stage = Stage::Take;
            stuckSince = {};
        }
        // A swap that has a stack on the pointer still ends.
        void Drop(const std::string& plugin) {
            const auto first = queue.begin() + (stage == Stage::Take || queue.empty() ? 0 : 1);
            queue.erase(std::remove_if(first, queue.end(),
                                       [&](const Move& move) {
                                           return move.plugin == plugin;
                                       }),
                        queue.end());
        }

        void Step(session::InventoryActions& actions, const session::CarriedItems& carried, TimePoint now) {
            if (queue.empty())
                return;
            if (now - tickStart >= std::chrono::milliseconds(50)) {
                tickStart = now;
                done = 0;
            }
            while (!queue.empty() && done < queue.front().perTick) {
                // The server has not answered yet, or the player holds something.
                if (actions.Busy() || (stage == Stage::Take && !carried.inventory.cursor.Empty())) {
                    if (stuckSince == TimePoint{})
                        stuckSince = now;
                    if (now - stuckSince > std::chrono::seconds(5))
                        Clear();
                    return;
                }
                stuckSince = {};
                if (!Advance(actions, carried, now))
                    return;
            }
        }

    private:
        enum class Stage : uint8_t { Take, Place, Return, Check };
        struct Move {
            std::string plugin;
            int from, to;
            uint32_t perTick;
        };

        void Finish() {
            queue.pop_front();
            stage = Stage::Take;
            ++done;
        }
        void Click(session::InventoryActions& actions, int slot, TimePoint now) {
            actions.ClickSlot(slot, false);
            clicked = slot;
            clickedAt = now;
        }
        // False when the next click has to wait.
        bool Advance(session::InventoryActions& actions, const session::CarriedItems& carried,
                     TimePoint now) {
            const Move& move = queue.front();
            const auto& view = carried.inventory;
            const auto empty = [&](int slot) {
                const auto* stack = session::StackAt(view, slot);
                return !stack || stack->Empty();
            };
            switch (stage) {
            case Stage::Take: {
                if (!ValidSlot(view, move.from) || !ValidSlot(view, move.to) || carried.Locked(move.from) ||
                    carried.Locked(move.to) || (empty(move.from) && empty(move.to))) {
                    Finish();
                    return true;
                }
                if (move.to < inventory::kHotbarCount || move.from < inventory::kHotbarCount) {
                    const bool key = move.to < inventory::kHotbarCount;
                    actions.HotbarKey(key ? move.from : move.to, key ? move.to : move.from);
                    Finish();
                    return true;
                }
                first = empty(move.from) ? move.to : move.from;
                // Two clicks on one slot would count as a double click.
                if (first == clicked && now - clickedAt < std::chrono::milliseconds(350))
                    return false;
                Click(actions, first, now);
                stage = Stage::Place;
                return true;
            }
            case Stage::Place:
                if (view.cursor.Empty()) { // the server refused
                    Finish();
                    return true;
                }
                Click(actions, first == move.from ? move.to : move.from, now);
                stage = Stage::Return;
                return true;
            case Stage::Return:
                if (view.cursor.Empty()) {
                    Finish();
                    return true;
                }
                Click(actions, first, now);
                stage = Stage::Check;
                return true;
            case Stage::Check:
                if (view.cursor.Empty())
                    Finish();
                else
                    Clear(); // what is left stays on the pointer of the player
                return true;
            }
            return false;
        }

        std::deque<Move> queue;
        Stage stage = Stage::Take;
        int first = -1, clicked = -1;
        uint32_t done = 0;
        TimePoint clickedAt{}, tickStart{}, stuckSince{};
    };
}

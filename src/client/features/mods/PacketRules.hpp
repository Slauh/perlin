#pragma once
#include "perlin/abi.hpp"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace perlin::mods {
    // What plugins asked to happen to packets, without a call into the plugin for each one. It knows
    // nothing of connections: the caller delivers what it returns. Not synchronized.
    class PacketRules {
    public:
        using Clock = std::chrono::steady_clock;
        using Body = std::vector<uint8_t>;
        static constexpr size_t kMaxRules = 64, kMaxHeld = 2048, kMaxBody = 1u << 20, kMaxHeldBytes = 8u << 20;
        static constexpr uint32_t kPacketIds = 1024;

        struct Packet {
            uint32_t id = 0;
            bool outgoing = false;
            Body body;
        };
        struct Hit {
            std::string owner;
            abi::EventPacketRuleHit event;
        };

        static bool Valid(const abi::PacketRule& rule) {
            const auto action = static_cast<uint8_t>(rule.action);
            return !rule.id.empty() && rule.id.size() <= 64 && static_cast<uint8_t>(rule.direction) <= 1 &&
                   action <= static_cast<uint8_t>(abi::PacketRuleAction::Duplicate) &&
                   rule.packets.size() <= 256 && rule.matches.size() <= 16 && rule.patches.size() <= 32 &&
                   rule.delayMs <= 60000 && rule.copies <= 16 && rule.ticks >= 0 && rule.chance >= 0 &&
                   rule.chance <= 1 &&
                   std::ranges::all_of(rule.packets,
                                       [](uint32_t id) {
                                           return id < kPacketIds;
                                       }) &&
                   std::ranges::all_of(rule.matches,
                                       [](const auto& match) {
                                           return match.mask.empty() ||
                                                  match.mask.size() == match.value.size();
                                       }) &&
                   std::ranges::all_of(rule.patches, [](const auto& patch) {
                       return patch.insert.size() <= kMaxBody;
                   });
        }

        // A rule that is replaced keeps what it holds.
        bool Set(const std::string& owner, abi::PacketRule wanted, Clock::time_point now) {
            if (!Valid(wanted))
                return false;
            auto it = Find(owner, wanted.id);
            if (it == rules.end()) {
                if (std::ranges::count(rules, owner, &Rule::owner) >= static_cast<long>(kMaxRules))
                    return false;
                it = rules.insert(rules.end(), Rule{});
                it->owner = owner;
            }
            it->ids.reset();
            for (const uint32_t id : wanted.packets)
                it->ids.set(id);
            it->until = wanted.ticks ? now + std::chrono::milliseconds(50) * wanted.ticks
                                     : Clock::time_point::max();
            it->uses = 0;
            it->ended = false;
            it->def = std::move(wanted);
            std::ranges::stable_sort(rules, {}, [](const Rule& rule) {
                return rule.def.order;
            });
            return true;
        }

        // What the removed rules held, oldest first.
        std::vector<Packet> Remove(const std::string& owner, const std::string& id) {
            std::vector<Held> held;
            std::erase_if(rules, [&](Rule& rule) {
                if (rule.owner != owner || (!id.empty() && rule.def.id != id))
                    return false;
                std::ranges::move(rule.held, std::back_inserter(held));
                return true;
            });
            return InOrder(std::move(held));
        }

        // The connection is gone, and with it everything that was meant for it.
        void DropHeld() {
            for (Rule& rule : rules) {
                rule.held.clear();
                rule.bytes = 0;
            }
        }

        bool Empty() const {
            return rules.empty();
        }

        // Cheap test before a packet is copied for Apply.
        bool Concerns(uint32_t id, bool outgoing) const {
            return id < kPacketIds && std::ranges::any_of(rules, [&](const Rule& rule) {
                       return !rule.ended && (rule.def.direction == abi::PacketDirection::Outgoing) == outgoing &&
                              (rule.ids.none() || rule.ids.test(id));
                   });
        }

        // Nothing when no rule applies. Otherwise the packets to deliver now in its place.
        std::optional<std::vector<Packet>> Apply(Packet packet, Clock::time_point now) {
            bool applied = false;
            uint32_t copies = 0;
            for (Rule& rule : rules) {
                if (rule.ended || now >= rule.until || !Matches(rule, packet))
                    continue;
                if (rule.def.chance < 1 && std::uniform_real_distribution<float>(0, 1)(random) >= rule.def.chance)
                    continue;
                const bool queues = rule.def.action == abi::PacketRuleAction::Delay ||
                                    rule.def.action == abi::PacketRuleAction::Hold;
                if (queues && !HasRoom(rule.owner, packet.body.size()))
                    continue;
                Count(rule, packet);
                applied = true;
                switch (rule.def.action) {
                case abi::PacketRuleAction::Pass:
                    return Copies(std::move(packet), copies);
                case abi::PacketRuleAction::Drop:
                    return std::vector<Packet>{};
                case abi::PacketRuleAction::Patch:
                    for (const auto& patch : rule.def.patches)
                        Patch(packet.body, patch);
                    break;
                case abi::PacketRuleAction::Duplicate:
                    copies = std::min(copies + rule.def.copies, 16u);
                    break;
                case abi::PacketRuleAction::Delay:
                case abi::PacketRuleAction::Hold: {
                    const bool timed = rule.def.action == abi::PacketRuleAction::Delay;
                    rule.bytes += packet.body.size();
                    rule.held.push_back({std::move(packet), nextToken++, now,
                                         timed ? now + std::chrono::milliseconds(rule.def.delayMs)
                                               : Clock::time_point::max()});
                    return std::vector<Packet>{};
                }
                }
            }
            if (!applied)
                return std::nullopt;
            return Copies(std::move(packet), copies);
        }

        // Delayed packets whose time has come, and all that ended rules still hold.
        std::vector<Packet> Due(Clock::time_point now) {
            std::vector<Held> due;
            for (Rule& rule : rules) {
                const bool over =
                    now >= rule.until || (rule.ended && rule.def.action == abi::PacketRuleAction::Hold);
                // A shorter delay that was set later must not let packets overtake each other.
                while (!rule.held.empty() && (over || now >= rule.held.front().due))
                    due.push_back(TakeAt(rule, 0));
            }
            std::erase_if(rules, [&](const Rule& rule) {
                return now >= rule.until || (rule.ended && rule.held.empty());
            });
            return InOrder(std::move(due));
        }

        std::vector<Hit> TakeHits() {
            std::vector<Hit> out;
            for (Rule& rule : rules)
                if (std::exchange(rule.reported, true) == false)
                    out.push_back({rule.owner, rule.last});
            return out;
        }

        std::vector<abi::PacketRuleState> States(const std::string& owner) const {
            std::vector<abi::PacketRuleState> out;
            for (const Rule& rule : rules)
                if (rule.owner == owner)
                    out.push_back({rule.def.id, rule.hits, static_cast<uint32_t>(rule.held.size()),
                                   static_cast<uint32_t>(rule.bytes)});
            return out;
        }

        std::vector<abi::PacketHeldEntry> List(const std::string& owner, const std::string& id, uint32_t limit,
                                               Clock::time_point now) const {
            std::vector<abi::PacketHeldEntry> out;
            for (const Rule& rule : rules)
                if (rule.owner == owner && (id.empty() || rule.def.id == id))
                    for (const Held& held : rule.held)
                        out.push_back(
                            {held.token, rule.def.id, Direction(held.packet), held.packet.id,
                             static_cast<uint32_t>(held.packet.body.size()),
                             static_cast<uint64_t>(
                                 std::chrono::duration_cast<std::chrono::microseconds>(now - held.arrival)
                                     .count())});
            std::ranges::sort(out, {}, &abi::PacketHeldEntry::token);
            if (limit && out.size() > limit)
                out.resize(limit);
            return out;
        }

        const Packet* Read(const std::string& owner, uint64_t token) const {
            for (const Rule& rule : rules)
                if (rule.owner == owner)
                    for (const Held& held : rule.held)
                        if (held.token == token)
                            return &held.packet;
            return nullptr;
        }

        bool Replace(const std::string& owner, uint64_t token, uint32_t id, Body body) {
            for (Rule& rule : rules)
                if (rule.owner == owner)
                    for (Held& held : rule.held)
                        if (held.token == token) {
                            const size_t rest = HeldBytes(owner) - held.packet.body.size();
                            if (id >= kPacketIds || body.size() > kMaxBody || rest + body.size() > kMaxHeldBytes)
                                return false;
                            rule.bytes += body.size() - held.packet.body.size();
                            held.packet.id = id;
                            held.packet.body = std::move(body);
                            return true;
                        }
            return false;
        }

        std::optional<Packet> Take(const std::string& owner, uint64_t token) {
            for (Rule& rule : rules)
                if (rule.owner == owner)
                    for (size_t i = 0; i < rule.held.size(); ++i)
                        if (rule.held[i].token == token)
                            return TakeAt(rule, i).packet;
            return std::nullopt;
        }

    private:
        struct Held {
            Packet packet;
            uint64_t token = 0;
            Clock::time_point arrival, due;
        };
        struct Rule {
            std::string owner;
            abi::PacketRule def;
            std::bitset<kPacketIds> ids;
            Clock::time_point until;
            uint64_t hits = 0, uses = 0;
            bool ended = false, reported = true;
            abi::EventPacketRuleHit last;
            std::deque<Held> held;
            size_t bytes = 0;
        };

        static abi::PacketDirection Direction(const Packet& packet) {
            return packet.outgoing ? abi::PacketDirection::Outgoing : abi::PacketDirection::Incoming;
        }

        // Where an offset points, counted from the end when it is negative.
        static std::optional<size_t> At(int32_t offset, size_t size) {
            const int64_t at = offset < 0 ? static_cast<int64_t>(size) + offset : offset;
            if (at < 0 || at > static_cast<int64_t>(size))
                return std::nullopt;
            return static_cast<size_t>(at);
        }

        static bool Matches(const Rule& rule, const Packet& packet) {
            if (rule.def.direction != Direction(packet) || packet.id >= kPacketIds ||
                (rule.ids.any() && !rule.ids.test(packet.id)))
                return false;
            return std::ranges::all_of(rule.def.matches, [&](const abi::PacketMatch& match) {
                const auto at = At(match.offset, packet.body.size());
                if (!at || packet.body.size() - *at < match.value.size())
                    return false;
                for (size_t i = 0; i < match.value.size(); ++i) {
                    const uint8_t mask = match.mask.empty() ? 0xFF : match.mask[i];
                    if ((packet.body[*at + i] & mask) != (match.value[i] & mask))
                        return false;
                }
                return true;
            });
        }

        static void Patch(Body& body, const abi::PacketPatch& patch) {
            const auto at = At(patch.offset, body.size());
            if (!at || patch.remove > body.size() - *at ||
                body.size() - patch.remove + patch.insert.size() > kMaxBody)
                return;
            const auto from = body.begin() + static_cast<std::ptrdiff_t>(*at);
            const auto next = body.erase(from, from + static_cast<std::ptrdiff_t>(patch.remove));
            body.insert(next, patch.insert.begin(), patch.insert.end());
        }

        static std::vector<Packet> Copies(Packet packet, uint32_t copies) {
            std::vector<Packet> out(copies, packet);
            out.push_back(std::move(packet));
            return out;
        }

        static std::vector<Packet> InOrder(std::vector<Held> held) {
            std::ranges::sort(held, {}, &Held::token);
            std::vector<Packet> out;
            out.reserve(held.size());
            for (Held& entry : held)
                out.push_back(std::move(entry.packet));
            return out;
        }

        static Held TakeAt(Rule& rule, size_t index) {
            const auto at = rule.held.begin() + static_cast<std::ptrdiff_t>(index);
            Held held = std::move(*at);
            rule.held.erase(at);
            rule.bytes -= held.packet.body.size();
            return held;
        }

        static void Count(Rule& rule, const Packet& packet) {
            ++rule.hits;
            if (rule.def.limit && ++rule.uses >= rule.def.limit)
                rule.ended = true;
            rule.last = {rule.def.id, Direction(packet), packet.id, rule.hits};
            rule.reported = false;
        }

        size_t HeldBytes(const std::string& owner) const {
            size_t bytes = 0;
            for (const Rule& rule : rules)
                if (rule.owner == owner)
                    bytes += rule.bytes;
            return bytes;
        }

        bool HasRoom(const std::string& owner, size_t size) const {
            size_t count = 0;
            for (const Rule& rule : rules)
                if (rule.owner == owner)
                    count += rule.held.size();
            return count < kMaxHeld && size <= kMaxBody && HeldBytes(owner) + size <= kMaxHeldBytes;
        }

        std::vector<Rule>::iterator Find(const std::string& owner, const std::string& id) {
            return std::ranges::find_if(rules, [&](const Rule& rule) {
                return rule.owner == owner && rule.def.id == id;
            });
        }

        std::vector<Rule> rules;
        uint64_t nextToken = 1;
        std::minstd_rand random{std::random_device{}()};
    };
}

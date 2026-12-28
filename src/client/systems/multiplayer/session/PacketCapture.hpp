#pragma once
#include <algorithm>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace perlin::session {
    // Owned by a single connection. No guest callbacks or network I/O under this lock.
    class PacketCapture {
    public:
        using Clock = std::chrono::steady_clock;
        struct Packet {
            uint32_t id;
            bool outgoing;
            std::vector<uint8_t> body;
            uint64_t token;
            Clock::time_point arrival;
        };
        struct Head {
            Packet packet{};
            uint64_t ageUs = 0, overflow = 0;
            uint32_t pending = 0;
        };

        bool Configure(const std::string& owner, std::span<const uint32_t> incoming,
                       std::span<const uint32_t> outgoing, int ticks) {
            if (ticks < 0 || ticks > 200 || incoming.size() > 1024 || outgoing.size() > 1024)
                return false;
            Mask mask;
            for (auto id : incoming) {
                if (id >= 1024)
                    return false;
                mask.set(id);
            }
            for (auto id : outgoing) {
                if (id >= 1024)
                    return false;
                mask.set(id + 1024);
            }
            std::lock_guard lock(mutex);
            const auto now = Clock::now();
            Expire(now);
            if (!ticks) {
                queues.erase(owner);
                UpdateActive();
                return true;
            }
            for (const auto& [name, queue] : queues)
                if (name != owner && (mask & queue.mask).any())
                    return false;
            auto& queue = queues[owner];
            queue.mask = mask;
            queue.until = now + std::chrono::milliseconds(50 * ticks);
            active.store(true);
            return true;
        }

        void SetDrops(bool outgoing, std::span<const uint32_t> ids) {
            std::bitset<1024> mask;
            for (auto id : ids)
                if (id < mask.size())
                    mask.set(id);
            std::lock_guard lock(mutex);
            drops[outgoing] = mask;
            UpdateActive();
        }

        std::vector<Packet> Drain(bool subscribe) {
            std::lock_guard lock(mutex);
            observing = subscribe;
            UpdateActive();
            std::vector<Packet> result;
            result.swap(events);
            eventBytes = 0;
            return result;
        }

        bool Hold(uint32_t id, bool outgoing, std::span<const uint8_t> body) {
            if (id >= 1024 || !active.load(std::memory_order_acquire))
                return false;
            std::lock_guard lock(mutex);
            if (observing && body.size() <= 65536 && events.size() < 2000 &&
                eventBytes + body.size() <= (8u << 20)) {
                events.push_back({id, outgoing, {body.begin(), body.end()}, 0, {}});
                eventBytes += body.size();
            }
            if (drops[outgoing].test(id))
                return true;
            if (queues.empty())
                return false;
            const auto now = Clock::now();
            Expire(now);
            for (auto& [name, queue] : queues) {
                if (!queue.mask.test(id + (outgoing ? 1024 : 0)))
                    continue;
                if (queue.items.size() >= 2048 || body.size() > (1u << 20) ||
                    queue.bytes + body.size() > (8u << 20)) {
                    ++queue.overflow;
                    return false;
                }
                queue.items.push_back({id, outgoing, {body.begin(), body.end()}, next++, now});
                queue.bytes += body.size();
                return true;
            }
            return false;
        }

        Head Peek(const std::string& owner) {
            std::lock_guard lock(mutex);
            const auto now = Clock::now();
            Expire(now);
            Head result;
            if (auto it = queues.find(owner); it != queues.end()) {
                auto& queue = it->second;
                result.overflow = queue.overflow;
                result.pending = static_cast<uint32_t>(queue.items.size());
                if (result.pending) {
                    result.packet = queue.items.front();
                    result.ageUs =
                        std::chrono::duration_cast<std::chrono::microseconds>(now - result.packet.arrival)
                            .count();
                }
            }
            return result;
        }

        std::optional<Packet> Take(const std::string& owner, uint64_t token) {
            std::lock_guard lock(mutex);
            Expire(Clock::now());
            auto it = queues.find(owner);
            if (it == queues.end() || it->second.items.empty() || it->second.items.front().token != token)
                return {};
            auto& queue = it->second;
            auto packet = std::move(queue.items.front());
            queue.items.pop_front();
            queue.bytes -= packet.body.size();
            return packet;
        }

    private:
        using Mask = std::bitset<2048>;
        struct Queue {
            Mask mask;
            Clock::time_point until;
            std::deque<Packet> items;
            size_t bytes = 0;
            uint64_t overflow = 0;
        };
        void Expire(Clock::time_point now) {
            std::erase_if(queues, [now](const auto& item) {
                return now >= item.second.until;
            });
            if (queues.empty())
                UpdateActive();
        }
        void UpdateActive() {
            active.store(observing || !queues.empty() || drops[0].any() || drops[1].any());
        }
        bool observing = false;
        std::vector<Packet> events;
        size_t eventBytes = 0;
        std::bitset<1024> drops[2];
        inline static std::atomic<uint64_t> next{1};
        std::atomic<bool> active{false};
        std::mutex mutex;
        std::map<std::string, Queue> queues;
    };
}

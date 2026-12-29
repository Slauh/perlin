#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace perlin::session {
    // One sticky cancellation flag also serves transports that poll an atomic directly.
    class JoinWake {
    public:
        void Signal(std::atomic<bool>& cancelled) noexcept {
            {
                std::lock_guard lock(mutex);
                cancelled.store(true, std::memory_order_release);
            }
            changed.notify_all();
        }

        bool Wait(const std::atomic<bool>& cancelled, std::chrono::milliseconds duration) {
            std::unique_lock lock(mutex);
            return changed.wait_for(lock, duration, [&] {
                return cancelled.load(std::memory_order_acquire);
            });
        }

    private:
        std::mutex mutex;
        std::condition_variable changed;
    };
}

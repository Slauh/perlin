#pragma once
#include <atomic>
#include <memory>
#include <utility>

namespace perlin {
    class MeshJobCounter {
    public:
        int Pending() const noexcept {
            return outstanding.load(std::memory_order_acquire);
        }

        void Wait() const noexcept {
            while (const int queued = Pending())
                outstanding.wait(queued, std::memory_order_relaxed);
        }

    private:
        friend class MeshJobLease;
        std::atomic<int> outstanding{0};
    };

    // Custom block rebuilds must wait until every queued closure releases the live block library.
    class MeshJobLease {
    public:
        explicit MeshJobLease(std::shared_ptr<MeshJobCounter> jobs) noexcept : counter(std::move(jobs)) {
            if (counter)
                counter->outstanding.fetch_add(1, std::memory_order_relaxed);
        }

        MeshJobLease(const MeshJobLease& other) noexcept : MeshJobLease(other.counter) {}
        MeshJobLease(MeshJobLease&&) noexcept = default;
        MeshJobLease& operator=(const MeshJobLease&) = delete;
        MeshJobLease& operator=(MeshJobLease&&) = delete;

        ~MeshJobLease() {
            if (counter && counter->outstanding.fetch_sub(1, std::memory_order_acq_rel) == 1)
                counter->outstanding.notify_all();
        }

    private:
        std::shared_ptr<MeshJobCounter> counter;
    };
}

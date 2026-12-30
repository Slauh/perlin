#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace perlin::gpu {
    class TranslucentNeighborhood {
    public:
        static constexpr int radius = 80;

        template <class Lookup, class Visit>
        void ForEach(float x, float z, uint64_t epoch, size_t count, Lookup lookup, Visit visit) {
            constexpr size_t linearScanThreshold = 2048;
            constexpr float coordinateLimit = 67108864.f;
            // A contiguous scan wins on small worlds. Fall back outside the range where
            // float coordinates can distinguish adjacent chunk centers reliably.
            if (count < linearScanThreshold ||
                !(std::abs(x) < coordinateLimit && std::abs(z) < coordinateLimit)) {
                for (size_t i = 0; i < count; ++i)
                    visit(i);
                return;
            }
            const int cx = static_cast<int>(std::floor(x / static_cast<float>(chunkWidth)));
            const int cz = static_cast<int>(std::floor(z / static_cast<float>(chunkWidth)));
            if (!valid || revision != epoch || cx != centerX || cz != centerZ) {
                size = 0;
                for (int dz = -reach; dz <= reach; ++dz)
                    for (int dx = -reach; dx <= reach; ++dx) {
                        const size_t index = lookup(cx + dx, cz + dz);
                        if (index < count)
                            indices[size++] = index;
                    }
                // Restore the original input order, including ties in the distance sort.
                std::sort(indices.begin(), indices.begin() + size);
                centerX = cx;
                centerZ = cz;
                revision = epoch;
                valid = true;
            }
            for (size_t i = 0; i < size; ++i)
                visit(indices[i]);
        }

    private:
        static constexpr int chunkWidth = 16;
        static constexpr int reach = (radius + chunkWidth - 1) / chunkWidth;
        std::array<size_t, (2 * reach + 1) * (2 * reach + 1)> indices{};
        size_t size = 0;
        uint64_t revision = 0;
        int centerX = 0, centerZ = 0;
        bool valid = false;
    };

    struct QuadSpan {
        uint32_t first = 0, end = 0;
        uint32_t Count() const {
            return end - first;
        }
        explicit operator bool() const {
            return first < end;
        }
        void Include(QuadSpan other) {
            if (!other)
                return;
            if (!*this) {
                *this = other;
                return;
            }
            first = std::min(first, other.first);
            end = std::max(end, other.end);
        }
    };

    // Changed sections can be far apart vertically. Skip large unchanged
    // gaps without creating an unbounded number of driver copy commands.
    struct QuadUploadRanges {
        static constexpr size_t minimumGapBytes = 4096;
        std::array<QuadSpan, 4> ranges{};
        size_t used = 0;
        explicit operator bool() const {
            return used != 0;
        }
        std::span<const QuadSpan> Spans() const {
            return {ranges.data(), used};
        }
        void Include(QuadSpan span, size_t bytesPerQuad) {
            if (!span)
                return;
            if (!used) {
                ranges[used++] = span;
                return;
            }
            // Usually ordered by section. Fold out-of-order or overlapping
            // inputs back into a single safe tail before considering a split.
            while (used > 1 && span.first < ranges[used - 1].first)
                span.Include(ranges[--used]);
            auto& tail = ranges[used - 1];
            if (used < ranges.size() && span.first > tail.end &&
                uint64_t{span.first - tail.end} * bytesPerQuad >= minimumGapBytes)
                ranges[used++] = span;
            else
                tail.Include(span);
        }
    };

    using QuadSortKey = std::pair<float, uint32_t>;

    // Squared distances are nonnegative. Their IEEE bits sort in the
    // same order. Stable radix passes preserve the original index tie break,
    // including after the stable insertion repair below.
    template <class Range> void RadixSortQuadRange(Range& keys) {
        if (keys.size() < 2)
            return;
        const auto bits = [](float distance) {
            return std::bit_cast<uint32_t>(distance) & 0x7fffffffU;
        };
        // Find the exact varying bit window. Nearby planes often share
        // an exponent, and regular grids also share low mantissa bits.
        const auto first = bits(keys.front().first);
        uint32_t changed = 0;
        uint32_t minimum = first, maximum = first;
        for (const auto& key : keys) {
            const auto value = bits(key.first);
            changed |= first ^ value;
            minimum = std::min(minimum, value);
            maximum = std::max(maximum, value);
        }
        if (!changed)
            return;
        static thread_local std::vector<QuadSortKey> scratch;
        scratch.resize(keys.size());
        // An odd number of scatters leaves the result in scratch. The
        // mesh sorter owns its working vector, so it can take the storage.
        const auto publish = [&] {
            if constexpr (std::is_same_v<Range, std::vector<QuadSortKey>>)
                keys.swap(scratch);
            else
                std::copy_n(scratch.data(), keys.size(), keys.data());
        };
        auto* from = keys.data();
        auto* to = scratch.data();
        const unsigned low = std::countr_zero(changed);
        const unsigned width = std::bit_width(changed) - low;
        if (width <= 8) {
            std::array<uint32_t, 256> next{};
            for (const auto& key : keys)
                ++next[(bits(key.first) >> low) & 255];
            uint32_t offset = 0;
            for (size_t i = next.size(); i-- > 0;)
                offset += std::exchange(next[i], offset);
            for (const auto& key : keys)
                to[next[(bits(key.first) >> low) & 255]++] = key;
            publish();
            return;
        }
        if (width <= 20) {
            // Two stable passes, with no copy back or rounding of close depths.
            const auto distribute = [&]<unsigned digit>() {
                constexpr unsigned bins = 1u << digit;
                constexpr unsigned mask = bins - 1;
                std::array<uint32_t, bins> lower{}, upper{};
                for (const auto& key : keys) {
                    const auto value = bits(key.first) >> low;
                    ++lower[value & mask];
                    ++upper[(value >> digit) & mask];
                }
                uint32_t l = 0, h = 0;
                for (unsigned i = bins; i-- > 0;)
                    l += std::exchange(lower[i], l);
                // All bits above the two digits are common. Only the occupied
                // interval of the upper histogram needs prefix offsets.
                const unsigned top = (maximum >> (low + digit)) & mask;
                const unsigned bottom = (minimum >> (low + digit)) & mask;
                for (unsigned i = top + 1; i-- > bottom;)
                    h += std::exchange(upper[i], h);
                for (const auto& key : keys)
                    to[lower[(bits(key.first) >> low) & mask]++] = key;
                for (const auto& key : scratch)
                    from[upper[(bits(key.first) >> (low + digit)) & mask]++] = key;
            };
            if (width <= 16)
                distribute.template operator()<8>();
            else
                distribute.template operator()<10>();
            return;
        }
        // A broad float distribution can still fit three radix digits.
        // Use the narrowest counters covering all significant bits.
        const auto wide = [&]<unsigned digit>() {
            constexpr unsigned bins = 1u << digit;
            constexpr unsigned mask = bins - 1;
            std::array<std::array<uint32_t, bins>, 3> counts{};
            for (const auto& key : keys) {
                const auto value = bits(key.first) >> low;
                ++counts[0][value & mask];
                ++counts[1][(value >> digit) & mask];
                ++counts[2][(value >> (digit * 2)) & mask];
            }
            const auto distribute = [&]<unsigned pass>() {
                const unsigned shift = low + pass * digit;
                if (!((changed >> shift) & mask))
                    return;
                auto& next = counts[pass];
                uint32_t offset = 0;
                // The high digit may wrap once across a power of two.
                // Its endpoints are less than one histogram apart.
                const auto top = pass == 2 ? (maximum >> shift) & mask : mask;
                const auto length = pass == 2 ? (maximum >> shift) - (minimum >> shift) + 1 : bins;
                for (unsigned i = 0; i < length; ++i)
                    offset += std::exchange(next[(top - i) & mask], offset);
                for (size_t i = 0; i < keys.size(); ++i)
                    to[next[(bits(from[i].first) >> shift) & mask]++] = from[i];
                std::swap(from, to);
            };
            distribute.template operator()<0>();
            distribute.template operator()<1>();
            distribute.template operator()<2>();
        };
        // Spanning 2.0 can change every exponent bit even when the
        // actual interval is small. Check aligned digit bounds directly.
        const auto fits = [&](unsigned digit) {
            const unsigned shift = low + 2 * digit;
            return shift >= 32 || (maximum >> shift) - (minimum >> shift) < (1u << digit);
        };
        if (fits(8))
            wide.template operator()<8>();
        else if (fits(9))
            wide.template operator()<9>();
        else if (fits(10))
            wide.template operator()<10>();
        else
            wide.template operator()<11>();
        if (from != keys.data())
            publish();
    }

    // Input keys retain the current draw order as their tie breaker. A
    // permutation cannot move an element across an unchanged prefix/suffix.
    template <class Range> QuadSpan SortQuadRange(Range& keys) {
        const auto before = [](const QuadSortKey& a, const QuadSortKey& b) {
            return a.first > b.first || (a.first == b.first && a.second < b.second);
        };
        size_t firstInversion = 1;
        while (firstInversion < keys.size() && !before(keys[firstInversion], keys[firstInversion - 1]))
            ++firstInversion;
        if (firstInversion >= keys.size())
            return {};

        // Small camera movements usually introduce a handful of inversions.
        // Repair these in place; cap the number of moves so a large camera
        // jump cannot turn this into a quadratic sort. The fallback uses
        // exactly the same distance and original-index comparator.
        constexpr size_t maxRepairMoves = 256;
        constexpr size_t radixSortThreshold = 1024;
        size_t remaining = std::min(keys.size(), maxRepairMoves);
        for (size_t i = firstInversion; i < keys.size(); ++i) {
            if (!before(keys[i], keys[i - 1]))
                continue;
            const auto key = keys[i];
            size_t j = i;
            while (j && before(key, keys[j - 1]) && remaining) {
                keys[j] = keys[j - 1];
                --j;
                --remaining;
            }
            keys[j] = key;
            if (!remaining) {
                if (keys.size() >= radixSortThreshold)
                    RadixSortQuadRange(keys);
                else
                    std::sort(keys.begin(), keys.end(), before);
                break;
            }
        }
        uint32_t first = 0, end = static_cast<uint32_t>(keys.size());
        while (first < end && keys[first].second == first)
            ++first;
        while (end > first && keys[end - 1].second == end - 1)
            --end;
        return {first, end};
    }

    inline void SortQuadDistances(std::span<QuadSortKey> keys) {
        RadixSortQuadRange(keys);
    }

    inline QuadSpan SortQuadKeys(std::span<QuadSortKey> keys) {
        return SortQuadRange(keys);
    }

    // References into the working vector may be invalidated.
    inline QuadSpan SortQuadKeys(std::vector<QuadSortKey>& keys) {
        return SortQuadRange(keys);
    }

    // A sort can move two pairs hundreds of quads apart within one section.
    // Split large identity gaps while keeping a fixed per-layer copy limit.
    inline void IncludeMovedQuads(QuadUploadRanges& writes, uint32_t offset,
                                  std::span<const QuadSortKey> keys, QuadSpan span, size_t bytesPerQuad) {
        uint32_t first = span.first;
        for (uint32_t i = first; i < span.end;) {
            if (writes.used == writes.ranges.size())
                break;
            if (keys[i].second != i) {
                ++i;
                continue;
            }
            const auto gap = i;
            while (i < span.end && keys[i].second == i)
                ++i;
            if (uint64_t{i - gap} * bytesPerQuad >= QuadUploadRanges::minimumGapBytes) {
                writes.Include({offset + first, offset + gap}, bytesPerQuad);
                first = i;
            }
        }
        writes.Include({offset + first, offset + span.end}, bytesPerQuad);
    }

    // Gather directly into sequential upload memory. Both vertex streams use
    // the same permutation, including ties inherited from previous frames.
    inline void StageQuadOrder(uint8_t* dst, const uint8_t* source, size_t bytes,
                               std::span<const uint32_t> order) {
        // Sorting by distance often leaves isolated quads. Specialize those
        // copies once per upload, while keeping bulk copies for adjacent runs.
        const auto stage = [&]<size_t Size>() {
            const size_t stride = Size ? Size : bytes;
            for (size_t i = 0; i < order.size();) {
                const size_t start = i++;
                const auto* src = source + size_t{order[start]} * stride;
                auto* out = dst + start * stride;
                if constexpr (Size != 0) {
                    if (i == order.size() || order[i] != order[start] + 1) {
#if defined(__clang__)
                        __builtin_memcpy_inline(out, src, Size);
#else
                        std::memcpy(out, src, Size);
#endif
                        continue;
                    }
                    ++i;
                }
                while (i < order.size() && order[i] == order[i - 1] + 1)
                    ++i;
                std::memcpy(out, src, (i - start) * stride);
            }
        };
        // Four vertices in the half-position, half-UV, compact, full and
        // two shader-pack layouts. Other strides use the general gather.
        switch (bytes) {
        case 80:
            return stage.operator()<80>();
        case 96:
            return stage.operator()<96>();
        case 112:
            return stage.operator()<112>();
        case 192:
            return stage.operator()<192>();
        case 272:
            return stage.operator()<272>();
        case 288:
            return stage.operator()<288>();
        default:
            return stage.operator()<0>();
        }
    }

    // Only the changed span needs scratch space. Unchanged interior entries
    // are left in place; source entries are read from the snapshot.
    template <class T>
    void PermuteQuadSpan(T* base, size_t elementsPerQuad, std::span<const QuadSortKey> keys, QuadSpan span,
                         std::vector<T>& scratch) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (!span)
            return;
        T* first = base + size_t{span.first} * elementsPerQuad;
        scratch.assign(first, base + size_t{span.end} * elementsPerQuad);
        for (uint32_t i = span.first; i < span.end; ++i) {
            const uint32_t from = keys[i].second;
            if (from == i)
                continue;
            std::memcpy(base + size_t{i} * elementsPerQuad,
                        scratch.data() + size_t{from - span.first} * elementsPerQuad,
                        elementsPerQuad * sizeof(T));
        }
    }
}

#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace perlin::gpu {
    // Bits follow mesh order, independent of world Y. The usual 24 sections
    // fit inline. Custom meshes over 64 sections use consecutive mask words.
    class SectionSelection {
    public:
        template <class Section, class Accept>
        bool Build(const std::vector<Section>& sections, std::vector<uint64_t>& overflow, Accept accept) {
            const auto select = [&](size_t first, size_t count) {
                uint64_t bits = 0;
                size_t i = 0;
                for (; i + 4 <= count; i += 4) {
                    const auto* group = sections.data() + first + i;
                    uint32_t mask = bool(accept(group[0]));
                    mask |= uint32_t{bool(accept(group[1]))} << 1;
                    mask |= uint32_t{bool(accept(group[2]))} << 2;
                    mask |= uint32_t{bool(accept(group[3]))} << 3;
                    bits |= uint64_t{mask} << i;
                }
                for (; i < count; ++i)
                    bits |= uint64_t{bool(accept(sections[first + i]))} << i;
                return bits;
            };
            const auto full = [](size_t count) {
                return count == 64 ? UINT64_MAX : (uint64_t{1} << count) - 1;
            };
            if (sections.size() <= 64) {
                maskOrOffset = select(0, sections.size());
                return maskOrOffset == full(sections.size());
            }
            const auto begin = overflow.size();
            bool all = true;
            uint64_t any = 0;
            for (size_t first = 0; first < sections.size(); first += 64) {
                const auto count = std::min<size_t>(64, sections.size() - first);
                const auto bits = select(first, count);
                overflow.push_back(bits);
                any |= bits;
                all &= bits == full(count);
            }
            // Reserve zero for empty. Offsets survive vector reallocations.
            if (!any)
                overflow.resize(begin);
            maskOrOffset = any ? begin + 1 : 0;
            return all;
        }

        bool Empty() const {
            return !maskOrOffset;
        }

        template <class Section, class Visit>
        void ForEach(const std::vector<Section>& sections, const std::vector<uint64_t>& overflow,
                     Visit visit) const {
            const auto emit = [&](size_t first, uint64_t bits) {
                for (; bits; bits &= bits - 1)
                    visit(sections[first + std::countr_zero(bits)]);
            };
            if (sections.size() <= 64) {
                emit(0, maskOrOffset);
            } else if (maskOrOffset) {
                size_t at = static_cast<size_t>(maskOrOffset - 1);
                for (size_t first = 0; first < sections.size(); first += 64)
                    emit(first, overflow[at++]);
            }
        }

    private:
        uint64_t maskOrOffset = 0;
    };
}

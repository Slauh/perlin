#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <array>
#include <optional>
#include <span>
#include <cstddef>
#include <algorithm>
#include <vector>
#include <cmath>

namespace perlin::gpu {
    // Stock CPU cave/face rejection cannot account for programmable position or
    // lighting. Keep frustum rejection only if the pack requests it, with a
    // margin for displaced vertices at section boundaries.
    inline constexpr float kPackFrustumMargin = 2.0f;
    template <class Frustum> Frustum PackTerrainFrustum(Frustum frustum, bool enabled) {
        for (auto& plane : frustum.planes) {
            if (!enabled) {
                for (float& value : plane)
                    value = 0.0f;
            } else {
                plane[3] += kPackFrustumMargin;
            }
        }
        if constexpr (requires { frustum.Refresh(); })
            frustum.Refresh();
        return frustum;
    }

    // A nonzero revision identifies one immutable run list from the mesh store.
    // Moving selections write directly into the destination and use revision zero.
    template <class Run>
    bool UpdatePackRuns(std::vector<Run>& runs, std::span<const Run> view, uint64_t revision,
                        uint64_t& previous) {
        if (revision && revision == previous)
            return false;
        previous = revision;
        if (view.empty())
            runs.clear();
        else if (view.data() != runs.data())
            runs.assign(view.begin(), view.end());
        return true;
    }

    // Preserve page boundaries and draw IDs. Singleton pages use a direct
    // draw, so only longer spans occupy the frame's indirect command ring.
    struct PackPageSpan {
        size_t end, command;
    };
    template <class Run>
    size_t PackIndirectSpans(const std::vector<Run>& runs, std::vector<PackPageSpan>& spans) {
        spans.clear();
        size_t commands = 0;
        for (size_t i = 0; i < runs.size();) {
            size_t j = i + 1;
            while (j < runs.size() && runs[j].page == runs[i].page)
                ++j;
            spans.push_back({j, commands});
            if (j - i > 1)
                commands += j - i;
            i = j;
        }
        return commands;
    }
    inline bool ShadowColumnCandidate(float x, float z, float cx, float cz, float reach) {
        return !(std::abs(x - cx) > reach + 48.f || std::abs(z - cz) > reach + 48.f);
    }

    template <class Run> bool SameShadowRuns(const std::vector<Run>& a, const std::vector<Run>& b) {
        if (a.size() != b.size())
            return false;
        if constexpr (sizeof(Run) == 3 * sizeof(uint32_t) && std::is_trivially_copyable_v<Run> &&
                      std::is_same_v<decltype(Run::page), uint32_t> &&
                      std::is_same_v<decltype(Run::first), uint32_t> &&
                      std::is_same_v<decltype(Run::count), uint32_t>) {
            if (a.size() >= 4)
                return !std::memcmp(a.data(), b.data(), a.size() * sizeof(Run));
        }
        return std::ranges::equal(a, b, [](const Run& x, const Run& y) {
            return x.page == y.page && x.first == y.first && x.count == y.count;
        });
    }

    // Culling can run every frame while selecting exactly the same ranges.
    // Compare the complete pre-sort list, including page relocation and
    // index counts. GPU ring allocations are always rebuilt for the new frame.
    template <class Run>
    bool UpdateShadowRuns(const std::vector<Run>& incoming, std::vector<Run>& previous,
                          std::vector<Run>& runs) {
        if (SameShadowRuns(incoming, previous))
            return false;
        const auto before = [](const Run& a, const Run& b) {
            return a.page != b.page ? a.page < b.page : a.first < b.first;
        };
        if (incoming.size() < 1024 || incoming.size() > UINT32_MAX) {
            runs = incoming;
            std::ranges::sort(runs, before);
        } else {
            // Stable low-to-high bytes give page-major, then offset order.
            // Reuse the expired cache as scratch and skip invariant bytes.
            std::array<std::array<uint32_t, 256>, 8> counts{};
            const auto key = [](const Run& run) {
                return (uint64_t{run.page} << 32) | run.first;
            };
            for (const auto& run : incoming) {
                const auto value = key(run);
                for (unsigned pass = 0; pass < 8; ++pass)
                    ++counts[pass][(value >> (8 * pass)) & 255];
            }
            runs.resize(incoming.size());
            previous.resize(incoming.size());
            const Run* source = incoming.data();
            Run* target = runs.data();
            for (unsigned pass = 0; pass < 8; ++pass) {
                auto& offsets = counts[pass];
                const auto digit = [&](const Run& run) {
                    return (key(run) >> (8 * pass)) & 255;
                };
                if (offsets[digit(incoming.front())] == incoming.size())
                    continue;
                uint32_t next = 0;
                for (auto& offset : offsets) {
                    const auto n = offset;
                    offset = next;
                    next += n;
                }
                for (size_t i = 0; i < incoming.size(); ++i)
                    target[offsets[digit(source[i])]++] = source[i];
                source = target;
                target = target == runs.data() ? previous.data() : runs.data();
            }
            if (source == previous.data())
                runs.swap(previous);
            else if (source == incoming.data())
                runs = incoming;
        }
        previous = incoming;
        std::size_t out = 0;
        for (const auto& run : runs) {
            if (out && runs[out - 1].page == run.page &&
                runs[out - 1].first + runs[out - 1].count == run.first)
                runs[out - 1].count += run.count;
            else
                runs[out++] = run;
        }
        runs.resize(out);
        return true;
    }

    // Exact inputs to CPU range selection, independent of shadow-map
    // contents. Programmable terrain does not use camera-dependent culling.
    struct PackShadowSelection {
        uint64_t epoch{};
        bool programmable{}, partial{}, translucent{}, cacheSolid{}, lightCull{}, viewCull{};
        float camX{}, camZ{}, reach{};
        std::array<std::array<double, 4>, 4> lightPlanes{};
        float viewPlanes[6][4]{};
        std::array<float, 6> shifts{};
        bool operator==(const PackShadowSelection&) const = default;
    };

    constexpr bool PackViewShadowCull(bool programmable, bool requested, bool viewValid) {
        return !programmable && requested && viewValid;
    }
}

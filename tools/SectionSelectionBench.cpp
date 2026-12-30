#include "client/systems/renderer/gpu/terrain/SectionSelection.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <random>
#include <type_traits>

using namespace perlin::gpu;

namespace {
    struct Column {
        std::vector<unsigned> sections;
        SectionSelection selected;
        size_t first, end;
        bool whole;
    };

    template <bool Inline> uint64_t Run(std::vector<Column>& columns) {
        std::vector<std::conditional_t<Inline, uint64_t, const unsigned*>> list;
        uint64_t hash = 0;
        const auto start = std::chrono::steady_clock::now();
        for (unsigned frame = 0; frame < 100; ++frame) {
            list.clear();
            const auto accept = [frame](unsigned value) {
                return ((value ^ frame) & 7) < 5;
            };
            for (auto& column : columns) {
                if constexpr (Inline) {
                    column.whole = column.selected.Build(column.sections, list, accept);
                } else {
                    column.first = list.size();
                    for (const auto& section : column.sections)
                        if (accept(section))
                            list.push_back(&section);
                    column.end = list.size();
                    column.whole = column.end - column.first == column.sections.size();
                    if (column.whole)
                        list.resize(column.first);
                }
            }
            const auto emit = [&](unsigned id) { hash = hash * 31 + id; };
            for (const auto& column : columns) {
                if (column.whole) {
                    for (auto id : column.sections)
                        emit(id);
                } else if constexpr (Inline) {
                    column.selected.ForEach(column.sections, list, emit);
                } else {
                    for (size_t i = column.first; i < column.end; ++i)
                        emit(*list[i]);
                }
            }
        }
        const auto elapsed = std::chrono::steady_clock::now() - start;
        std::printf("%s %.3f ms %zu bytes\n", Inline ? "inline" : "reference",
                    std::chrono::duration<double, std::milli>(elapsed).count(),
                    list.capacity() * sizeof(list[0]));
        return hash;
    }
}

int main() {
    std::mt19937 rng(400);
    std::vector<Column> columns(4096);
    for (auto& column : columns) {
        column.sections.resize(24);
        for (auto& value : column.sections)
            value = rng();
    }
    if (Run<false>(columns) != Run<true>(columns))
        std::abort();
    for (size_t i = 0; i < columns.size(); ++i) {
        auto& sections = columns[i].sections;
        sections.resize(i % 97);
        std::iota(sections.begin(), sections.end(), 0u);
    }
    if (Run<false>(columns) != Run<true>(columns))
        std::abort();
}

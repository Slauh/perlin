#include "client/ui/UiLayout.hpp"
#include "client/ui/UiExpr.hpp"
#include <gtest/gtest.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
    using namespace perlin;
    using namespace perlin::ui;

    struct CacheData final : UiData {
        int rows = 50;
        int firstRow = 0;
        bool Global(const std::string&, json::Value&) const override {
            return false;
        }
        int CollectionSize(const std::string& name) const override {
            return name == "rows" ? rows : 0;
        }
        bool CollectionValue(const std::string&, int, const std::string&, json::Value&) const override {
            return false;
        }
        std::vector<FactoryItem> Factory(const std::string& name) const override {
            if (name != "rows")
                return {};
            std::vector<FactoryItem> items;
            for (int i = firstRow; i < firstRow + rows; ++i) {
                FactoryItem item{"row", {}, "rows", i, {}, 0};
                item.identity = "row:" + std::to_string(i);
                item.vars["$text"] = json::Value::MakeLiteralString("row " + std::to_string(i));
                items.push_back(std::move(item));
            }
            return items;
        }
    };
}

TEST(UiFactoryCache, KeepsTheActiveTemplateSet) {
    // HUDs use several factories with many distinct variables (one per chat message).
    // More live specializations than the old 128-entry cache must stay reusable.
    const auto dir = std::filesystem::temp_directory_path() /
                     ("perlin-ui-factory-cache-" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "cache.json") << R"UI({"namespace":"cache",
        "row":{"type":"label","size":[60,10],"text":"$text","localize":false},
        "page":{"type":"panel","size":[320,180],"controls":[
            {"a":{"type":"panel","factory":{"name":"rows","max_children_size":50,
                "control_ids":{"row":"cache.row"}}}},
            {"b":{"type":"panel","factory":{"name":"rows","max_children_size":50,
                "control_ids":{"row":"cache.row"}}}},
            {"c":{"type":"panel","factory":{"name":"rows","max_children_size":50,
                "control_ids":{"row":"cache.row"}}}},
            {"d":{"type":"panel","factory":{"name":"rows","max_children_size":50,
                "control_ids":{"row":"cache.row"}}}},
            {"e":{"type":"panel","factory":{"name":"rows","max_children_size":50,
                "control_ids":{"row":"cache.row"}}}}
        ]}})UI";
    UiLibrary lib;
    lib.SetRoots({dir.string()});
    ASSERT_TRUE(lib.Scan());
    BuildReport report;
    auto root = BuildTree(lib, "cache.page", {}, report, true);
    ASSERT_TRUE(root);
    UiServices runtime;
    runtime.factoryTemplate = [&](DeferredFactory& factory) {
        BuildReport rows;
        return CompileFactory(lib, factory, rows);
    };
    FactoryTemplates templates;
    size_t prepared = 0;
    templates.Bind(
        runtime,
        [&]() -> UiLibrary& {
            return lib;
        },
        [&](Node&) {
            ++prepared;
        });
    CacheData data;
    EvaluationCache cache;
    const auto* first = EvaluateTree(*root, data, runtime, cache, 320, 180);
    ASSERT_TRUE(first);
    EXPECT_EQ(cache.rebuiltControls, 256u) << "root + five factories + five sets of 50 rows";
    const auto* second = EvaluateTree(*root, data, runtime, cache, 320, 180);
    ASSERT_TRUE(second);
    EXPECT_GE(cache.reusedControls, 250u);
    EXPECT_LE(cache.rebuiltControls, 12u) << "the active template working set must survive evaluations";
    EXPECT_EQ(prepared, 250u);
    // Each list drops one row and appends a new one. The other 49 keep their identities.
    ++data.firstRow;
    ASSERT_TRUE(EvaluateTree(*root, data, runtime, cache, 320, 180));
    EXPECT_EQ(prepared, 255u);

    // A delimiter in a component must not turn two distinct paths into a cache hit.
    DeferredFactory left;
    left.ns = "cache";
    left.parentPath = "root|feed";
    left.key = "row@cache.row";
    auto right = left;
    right.ns = "cache|root";
    right.parentPath = "feed";
    const Vars vars{{"$text", json::Value::MakeLiteralString("same")}};
    const auto a = runtime.specializedFactoryTemplate(left, vars);
    const auto b = runtime.specializedFactoryTemplate(right, vars);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    EXPECT_NE(a->path, b->path);
    EXPECT_EQ(a, runtime.specializedFactoryTemplate(left, vars));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

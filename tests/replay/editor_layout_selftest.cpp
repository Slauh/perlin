#include "client/ui/ReplayControls.hpp"
#include "client/ui/ReplayKit.hpp"
#include "util/TextMetrics.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <string>
#include <utility>

using namespace perlin::ui;

namespace {
    constexpr std::pair<int, int> kGuiSizes[] = {{320, 240}, {427, 240}, {480, 270}, {600, 270},
                                                 {640, 360}, {853, 480}, {1280, 720}};

    EditorModel FilledModel() {
        EditorModel m;
        m.durationMs = m.viewSpanMs = 80000;
        m.timeMs = 45000;
        m.inMs = 5000;
        m.outMs = 78000;
        m.title = "A replay with a name that goes on and on and does not end where the bar does";
        m.dirty = m.canUndo = m.canRedo = true;
        m.view = "Player";
        m.status = "A message that is also far too long for the small picture of a small window";
        m.shots = {{0, 20000, "Fly", {}}, {20000, 20010, "Circle", {}}, {20010, 80000, "Still", {}, true}};
        m.marks = {{0, "Kill"}, {40000, "Marker 1"}, {80000, "Death"}};
        const char* ids[] = {"speed:0", "clip:0", "text:0", "day:0", "clip:1", "clip:2"};
        for (size_t i = 0; i < m.tracks.size(); ++i)
            m.tracks[i] = {
                {ids[i], 10000, 60000, "A label that is longer than its bar", "#4a4d55", i == 2, true, true}};
        m.heading = "A song with a very long file name.mp3";
        m.detail = "0:50";
        using Kind = EditorRow::Kind;
        const Kind kinds[] = {Kind::Choice, Kind::Slider, Kind::Step, Kind::Toggle,
                              Kind::Button, Kind::Input,  Kind::Info, Kind::Header};
        for (int i = 0; i < 40; ++i) {
            EditorRow row;
            row.kind = kinds[i % 8];
            row.id = "r" + std::to_string(i);
            row.label = "Row";
            row.value = "1";
            m.rows.push_back(std::move(row));
        }
        return m;
    }

    bool Has(const EditorBuilt& built, const std::string& id) {
        return std::ranges::contains(built.hits, id, &EditorHit::id);
    }
}

class EditorFits : public testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(EditorLayout, EditorFits, testing::Bool());

TEST_P(EditorFits, EverythingLiesInsideEveryWindow) {
    const bool touch = GetParam();
    for (const auto& [w, h] : kGuiSizes)
        for (int tracks = 0; tracks <= kAllEditorTracks; ++tracks) {
            SCOPED_TRACE(std::to_string(w) + "x" + std::to_string(h) + " tracks " + std::to_string(tracks));
            const EditorModel m = FilledModel();
            const EditorLayout l = ComputeEditorLayout(w, h, {.touch = touch}, static_cast<uint8_t>(tracks));
            const EditorBuilt built = BuildEditor(m, l);
            for (const EditorHit& hit : built.hits) {
                EXPECT_GT(hit.w, 0) << hit.id;
                EXPECT_GT(hit.h, 0) << hit.id;
                EXPECT_GE(hit.x, 0) << hit.id;
                EXPECT_GE(hit.y, 0) << hit.id;
                EXPECT_LE(hit.x + hit.w, l.guiW + 4) << hit.id;
                EXPECT_LE(hit.y + hit.h, l.guiH + 1) << hit.id;
            }
            for (const char* id :
                 {"m_watch", "m_undo", "m_redo", "m_export", "v_view", "t_back", "t_play", "t_fwd", "add",
                  "ruler", "range_in", "range_out", "bar:shot:0", "bar:shot:1", "from:shot:2", "r0"})
                EXPECT_TRUE(Has(built, id)) << id;
            EXPECT_EQ(Has(built, "bar:text:0"), l.Shows(EditorTrack::Text));

            EXPECT_GE(l.previewY, l.barH);
            EXPECT_GE(l.previewH, touch ? 24 : 40);
            EXPECT_NEAR(l.previewW / l.previewH, l.guiW / l.guiH, 0.06f);
            EXPECT_LE(l.previewY + l.previewH, l.transportY);
            EXPECT_LE(l.transportY + l.transportH, l.dockY);
            EXPECT_LE(l.previewX + l.previewW, l.panelX);
            EXPECT_LE(l.panelY + l.panelH, l.dockY);
            EXPECT_LE(l.tracksY + static_cast<float>(l.trackCount) * l.trackPitch, l.scrollY);
        }
}

TEST(EditorLayout, ButtonsAreWideEnoughForTheirText) {
    for (const auto& [w, h] : kGuiSizes) {
        const EditorBuilt built = BuildEditor(FilledModel(), ComputeEditorLayout(w, h));
        for (const SceneNode& node : built.doc.scene.nodes)
            if (node.kind == SceneNode::Button && !node.runs.empty())
                EXPECT_LE(perlin::text::DefaultTextWidth(node.runs.front().text), node.w - 2)
                    << node.id << " at width " << w;
    }
}

TEST(EditorLayout, AFingerHitsWhatIsSmall) {
    const EditorLayout l = ComputeEditorLayout(600, 270, {.touch = true});
    const EditorBuilt built = BuildEditor(FilledModel(), l);
    const auto handle = std::ranges::find(built.hits, std::string("range_in"), &EditorHit::id);
    ASSERT_NE(handle, built.hits.end());
    const float x = handle->x - 3, y = handle->y + 2;
    EXPECT_NE(built.At(x, y)->id, "range_in");
    EXPECT_EQ(built.At(x, y, 9)->id, "range_in");
    for (const EditorHit& hit : built.hits)
        if (hit.id.starts_with("m_") || hit.id.starts_with("t_") || hit.id == "add" || hit.id == "v_view")
            EXPECT_GE(hit.h, 20) << hit.id;
}

TEST(EditorLayout, OnlyTracksThatHoldSomethingTakeSpace) {
    const EditorLayout empty = ComputeEditorLayout(480, 270);
    const EditorLayout music = ComputeEditorLayout(480, 270, {}, EditorTrackBit(EditorTrack::Music));
    EXPECT_EQ(empty.trackCount, 0);
    EXPECT_EQ(music.trackCount, 1);
    EXPECT_TRUE(music.Shows(EditorTrack::Music));
    EXPECT_FALSE(music.Shows(EditorTrack::Speed));
    EXPECT_GT(empty.previewH, music.previewH);
    EXPECT_GT(ComputeEditorLayout(480, 270, {.inspector = false}).previewW, 0);
    EXPECT_FALSE(ComputeEditorLayout(480, 270, {.inspector = false}).InPanel(400, 60));
}

TEST(EditorLayout, AnEmptyFilmSaysWhatToDo) {
    for (const auto& [w, h] : kGuiSizes) {
        EditorModel m;
        const EditorBuilt built = BuildEditor(m, ComputeEditorLayout(w, h));
        EXPECT_TRUE(SceneHasText(built.doc, "press Add")) << w;
        EXPECT_FALSE(Has(built, "bar:shot:0"));
    }
}

TEST(EditorLayout, AMenuLiesOverEverythingAndInsideTheWindow) {
    for (const auto& [w, h] : kGuiSizes)
        for (const char* owner : {"add", "v_view", "r0"}) {
            EditorModel m = FilledModel();
            m.menu.owner = owner;
            for (int i = 0; i < 8; ++i)
                m.menu.items.push_back({"pick=" + std::to_string(i), "Through the player's eyes"});
            const EditorLayout l = ComputeEditorLayout(w, h, {}, kAllEditorTracks);
            const EditorBuilt built = BuildEditor(m, l);
            int items = 0;
            for (const EditorHit& hit : built.hits)
                if (hit.id.starts_with("pick=")) {
                    ++items;
                    EXPECT_GE(hit.x, 0);
                    EXPECT_GE(hit.y, 0);
                    EXPECT_LE(hit.x + hit.w, l.guiW);
                    EXPECT_LE(hit.y + hit.h, l.guiH);
                    const EditorHit* top = built.At(hit.x + 2, hit.y + 5);
                    ASSERT_NE(top, nullptr);
                    EXPECT_EQ(top->id, hit.id) << owner;
                }
            EXPECT_EQ(items, 8) << owner;
            ASSERT_NE(built.At(1, 1), nullptr);
            EXPECT_EQ(built.At(1, 1)->id, "menu_shade");
        }
}

TEST(EditorLayout, SettingsScrollToTheirLastRow) {
    const EditorModel full = FilledModel();
    for (const auto& [w, h] : kGuiSizes) {
        const EditorLayout l = ComputeEditorLayout(w, h);
        EditorModel m = full;
        m.sideScroll = EditorPanelMaxScroll(l, m.rows);
        EXPECT_TRUE(Has(BuildEditor(m, l), "r37")) << "the last row that can be pressed, at width " << w;
        m.rows.resize(2);
        EXPECT_EQ(EditorPanelMaxScroll(l, m.rows), 0);
    }
}

TEST(EditorLayout, TheLastShotStaysVisibleWhenItHasNoLength) {
    EditorModel m;
    m.durationMs = m.viewSpanMs = 1000;
    m.shots = {{0, 1000, "Fly", {}}, {1000, 1000, "Fly", {}}};
    const EditorLayout l = ComputeEditorLayout(480, 270);
    const EditorBuilt built = BuildEditor(m, l);
    const auto hit = std::ranges::find(built.hits, std::string("bar:shot:1"), &EditorHit::id);
    ASSERT_NE(hit, built.hits.end());
    EXPECT_GE(hit->w, 5);
    EXPECT_LE(hit->x + hit->w, l.tlX1 + 1);
}

TEST(EditorLayout, TimeAndPlaceMatch) {
    EditorModel m = FilledModel();
    m.viewStartMs = 12000;
    m.viewSpanMs = 9000;
    const EditorLayout l = ComputeEditorLayout(640, 360);
    EXPECT_NEAR(EditorTimeAtX(l, m, EditorXAtTime(l, m, 12345)), 12345, 1);
}

TEST(EditorLayout, LongTextEndsWithDots) {
    EXPECT_EQ(studio::Fit("Short", 100), "Short");
    const std::string cut = studio::Fit("Nodebuff FFA with friends", 60);
    EXPECT_TRUE(cut.ends_with("..."));
    EXPECT_LE(perlin::text::DefaultTextWidth(cut), 60);
    EXPECT_EQ(studio::Fit("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 20), "\xC3\xA9\xC3\xA9...");
}
